#include "tactical_map.hpp"
#include "combat_math.hpp"
#include <stdexcept>

namespace swiv3d::host {
namespace {
constexpr int side = static_cast<int>(map_side);
constexpr int mask = side - 1;
constexpr int left = 12, top = 70, width = 150, height = 250;
constexpr int cx = left + width / 2, cy = top + height / 2;
constexpr int land = 64, water = 128, symbols = 192;

int offset(int delta) {
    return ((delta + side / 2) & mask) - side / 2;
}
}

void MapSurvey::observe(std::array<int, 2> tile) {
    constexpr int radius = 4;
    const int x = tile[0] / cell, z = tile[1] / cell;
    const int current = z * side + x;
    if (current == previous_cell_) { return; }
    previous_cell_ = current;
    for (int row = z - radius; row <= z + radius; ++row) {
        for (int col = x - radius; col <= x + radius; ++col) {
            seen_.set((row & (side - 1)) * side + (col & (side - 1)));
        }
    }
}

bool MapSurvey::known(int x, int z) const {
    return seen_.test((z / cell & (side - 1)) * side + (x / cell & (side - 1)));
}

TacticalMap::TacticalMap(const MissionState& state, std::vector<std::uint8_t> heights,
                         const std::vector<std::uint8_t>& textures, const MapSurvey& survey)
    : progress_(std::to_string(state.objectives_completed) + " / " + std::to_string(state.objectives)),
      terrain_(std::move(heights)) {
    if (terrain_.size() != side * side || textures.size() != terrain_.size()) {
        throw std::runtime_error("Invalid terrain map");
    }
    for (std::size_t i = 0; i < terrain_.size(); ++i) {
        const bool wet = (state.water_flags & 1) && (textures[i] & 224) == 0;
        terrain_[i] = static_cast<std::uint8_t>((wet ? water : land) + terrain_[i] / 4);
    }
    for (const auto& actor : state.entities) {
        const auto& w = actor.words;
        const int x = (w[7] >> 14) & mask, z = (w[9] >> 14) & mask;
        if (actor.slot == state.player) {
            x_ = x;
            z_ = z;
            heading_ = w[13];
            continue;
        }
        if (w[1] == 0) { continue; }
        const auto kind = static_cast<Behavior>(w[26]);
        if ((kind == Behavior::pickup || kind == Behavior::arcade_repair) && w[20] == 0 && survey.known(x, z)) {
            markers_.push_back({x, z, Symbol::pickup});
        } else if ((kind == Behavior::change_station || kind == Behavior::ski_station ||
                    kind == Behavior::skimmer_station || kind == Behavior::hover_station) &&
                   (w[20] == 0 || w[20] == 5)) {
            markers_.push_back({x, z, w[20] == 5 ? Symbol::helicopter : Symbol::ground, survey.known(x, z)});
        }
        if ((w[1] & 0x2000) && std::any_of(state.objective_targets.begin(), state.objective_targets.end(),
            [&](const ObjectiveState& target) {
                return target.entity == actor.slot && target.priority == state.objective_targets.front().priority;
            })) {
            markers_.push_back({x, z, Symbol::objective});
        }
    }
}

void TacticalMap::draw(MissionFrame& frame, int zoom, StationView stations) const {
    using namespace detail::combat_math;
    const auto colour = [&](int index, int r, int g, int b) {
        frame.palette[index * 3] = static_cast<std::uint8_t>(r);
        frame.palette[index * 3 + 1] = static_cast<std::uint8_t>(g);
        frame.palette[index * 3 + 2] = static_cast<std::uint8_t>(b);
    };
    for (int i = 0; i < 64; ++i) {
        colour(land + i, 6 + i / 2, 16 + i / 2, 12 + i / 4);
        colour(water + i, 3, 9 + i / 4, 18 + i / 3);
    }
    colour(symbols, 63, 63, 63);
    colour(symbols + 1, 63, 26, 13);
    colour(symbols + 2, 24, 63, 27);
    colour(symbols + 3, 63, 53, 9);
    colour(symbols + 4, 12, 59, 63);
    const int extent = side / zoom;
    for (int y = top; y < top + height; ++y) {
        const int z = (z_ + (cy - y) * extent / height) & mask;
        for (int x = left; x < left + width; ++x) {
            const int column = (x_ + (x - cx) * extent / width) & mask;
            frame.pixels[y * image_width + x] = terrain_[z * side + column];
        }
    }
    // Each symbol uses five columns and double-height rows in the 320 x 400 UI.
    constexpr int glyphs[][5] = {{4, 14, 31, 14, 4}, {4, 10, 17, 10, 4}, {4, 4, 31, 4, 4},
                                 {31, 17, 17, 17, 31}, {17, 17, 31, 17, 17}};
    const auto symbol = [&](int x, int y, Symbol kind) {
        const int index = static_cast<int>(kind);
        for (int row = -1; row <= 5; ++row) {
            for (int col = -1; col <= 5; ++col) {
                const bool ink = row >= 0 && row < 5 && col >= 0 && col < 5 && (glyphs[index][row] & (1 << col));
                const auto address = (y + row * 2 - 4) * image_width + x + col - 2;
                frame.pixels[address] = frame.pixels[address + image_width] =
                    static_cast<std::uint8_t>(ink ? symbols + index : 0);
            }
        }
    };
    for (const auto& marker : markers_) {
        if (!marker.discovered && stations == StationView::discovered) { continue; }
        const int x = cx + offset(marker.x - x_) * width / extent;
        const int y = cy - offset(marker.z - z_) * height / extent;
        if (x >= left && x < left + width && y >= top && y < top + height) {
            symbol(x, y, marker.kind);
        }
    }
    symbol(cx, cy, Symbol::player);
    for (int step = 0; step <= 18; ++step) {
        const int x = cx + sine(heading_) * step * width / (256 * height);
        const int y = cy - cosine(heading_) * step / 256;
        frame.pixels[y * image_width + x] = symbols;
    }
    for (int i = 0; i < 5; ++i) {
        symbol(178, 94 + i * 35, static_cast<Symbol>(i));
    }
}
}
