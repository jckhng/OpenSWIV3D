#include "repair_guide.hpp"
#include "pickup_types.hpp"

#include <algorithm>
#include <cmath>

namespace swiv3d::detail {
namespace {
constexpr int side = static_cast<int>(map_side);
constexpr int mask = side - 1;
constexpr int tile_size = 64;
constexpr int world = side * tile_size;
constexpr int fixed_scale = 256;
constexpr int max_rise = 16; // One tile of rise per tile of travel.
constexpr int low_percent = 40, critical_percent = 20;

int delta(int difference) {
    return ((difference + world / 2) & (world - 1)) - world / 2;
}

int tile(int x, int z) {
    return (z & mask) * side + (x & mask);
}

int location(const EntityState& actor) {
    return tile(actor.words[7] >> 14, actor.words[9] >> 14);
}

bool repair(const EntityState& actor) {
    const auto& w = actor.words;
    const auto kind = static_cast<Behavior>(w[26]);
    return (kind == Behavior::pickup || kind == Behavior::secret_pickup || kind == Behavior::arcade_repair) &&
           w[1] != 0 && w[20] == 0 && w[21] >= pickup_base + repair_small &&
           w[21] <= pickup_base + repair_overcharge;
}
}

void RepairNavigator::route(int start, const std::uint8_t* heights, const std::uint8_t* textures) {
    origin_ = start;
    path_.clear();
    queue_.clear();
    constexpr int unseen = -1, goal = -2;
    parent_.assign(side * side, unseen);
    const auto dry = [&](int index) { return !avoid_water_ || textures[index] >= 4; };
    for (const auto& entry : goals_) {
        if (dry(entry.first)) { parent_[entry.first] = goal; }
    }
    if (parent_[start] == goal) {
        path_.push_back(start);
        return;
    }
    queue_.push_back(start);
    parent_[start] = start;
    for (std::size_t i = 0; i < queue_.size(); ++i) {
        const int here = queue_[i], x = here & mask, z = here / side;
        const auto passable = [&](int next) {
            return dry(next) && std::abs(heights[next] - heights[here]) <= max_rise;
        };
        // Prefer straight approaches when several paths take the same number of steps.
        constexpr int offsets[][2] = {{1,0},{-1,0},{0,1},{0,-1},{1,1},{-1,1},{1,-1},{-1,-1}};
        for (const auto& [dx, dz] : offsets) {
            const int next = tile(x + dx, z + dz);
            if (parent_[next] >= 0 || !passable(next)) { continue; }
            if (dx && dz && (!passable(tile(x + dx, z)) || !passable(tile(x, z + dz)))) { continue; }
            if (parent_[next] == goal) {
                path_.push_back(next);
                for (int p = here; p != start; p = parent_[p]) { path_.push_back(p); }
                return;
            }
            parent_[next] = here;
            queue_.push_back(next);
        }
    }
}

std::optional<RepairGuide> RepairNavigator::locate(const MissionState& state, const EntityState& player,
                                                   const std::uint8_t* heights, const std::uint8_t* textures) {
    const auto& w = player.words;
    const std::int64_t health = w[2];
    if (health <= 0 || health * 100 >= normal_health * low_percent || state.finish != FinishKind::none ||
        state.flight.control != PlayerControl::normal || (w[1] & 0x40) != 0) {
        return {};
    }
    const auto craft = state.flight.craft;
    const bool ground = craft != CraftKind::helicopter && craft != CraftKind::hover;
    const bool avoid_water = (state.water_flags & 2) != 0 && craft != CraftKind::skimmer;
    const bool critical = health * 100 < normal_health * critical_percent;
    const int x = w[7] / fixed_scale, z = w[9] / fixed_scale;
    std::vector<std::pair<int, int>> candidates;
    std::optional<RepairGuide> result;
    int best = world * world;
    for (const auto& actor : state.entities) {
        if (!repair(actor)) { continue; }
        const int dx = delta(actor.words[7] / fixed_scale - x), dz = delta(actor.words[9] / fixed_scale - z);
        const int distance = dx * dx + dz * dz;
        if (ground) {
            candidates.emplace_back(location(actor), actor.slot);
        } else if (distance < best) {
            best = distance;
            result = RepairGuide{actor.slot, dx, dz, static_cast<int>(std::ceil(std::sqrt(best) / tile_size)), critical};
        }
    }
    if (!ground || candidates.empty()) { return result; }
    const int start = location(player);
    if (start != origin_ && !path_.empty() && path_.back() == start && path_.size() > 1) {
        // The remaining suffix is still a shortest path when the vehicle follows it.
        path_.pop_back();
        origin_ = start;
    }
    if (start != origin_ || candidates != goals_ || avoid_water_ != avoid_water) {
        goals_ = std::move(candidates);
        avoid_water_ = avoid_water;
        route(start, heights, textures);
    }
    if (path_.empty()) { return {}; }
    const auto goal = std::find_if(goals_.begin(), goals_.end(), [&](const auto& entry) {
        return entry.first == path_.front();
    });
    // Follow a short straight section, without pointing across a bend in the route.
    int next = path_.back();
    const int sx = delta((next % side - start % side) * tile_size);
    const int sz = delta((next / side - start / side) * tile_size);
    for (std::size_t step = 2; step <= std::min<std::size_t>(path_.size(), 4); ++step) {
        const int candidate = path_[path_.size() - step];
        if (delta((candidate % side - next % side) * tile_size) != sx ||
            delta((candidate / side - next / side) * tile_size) != sz) { break; }
        next = candidate;
    }
    const int dx = delta((next % side) * tile_size + tile_size / 2 - x);
    const int dz = delta((next / side) * tile_size + tile_size / 2 - z);
    return RepairGuide{goal->second, dx, dz, static_cast<int>(path_.size()), critical};
}
}
