#pragma once

#include "mission_render.hpp"
#include "entity_index.hpp"
#include "flight.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace swiv3d::detail {

constexpr std::uint64_t nanoseconds_per_second = 1000000000;
constexpr std::uint32_t smooth_frame_rate = 60;

class PresentationClock {
public:
    void elapse(std::uint64_t nanoseconds) {
        const auto partial = (nanoseconds % nanoseconds_per_second) * smooth_frame_rate + fraction_;
        ready_ = ready_ || nanoseconds >= nanoseconds_per_second || partial >= nanoseconds_per_second;
        fraction_ = partial % nanoseconds_per_second;
    }

    bool take_frame() { return std::exchange(ready_, false); }

    // Use the existing presentation phase so late frames never push back the
    // next deadline. Leave time for timer granularity and the display handoff.
    std::chrono::nanoseconds swap_delay() const {
        constexpr auto lead = std::chrono::milliseconds(2);
        const std::chrono::nanoseconds remaining((nanoseconds_per_second - fraction_) / smooth_frame_rate);
        return std::max(std::chrono::nanoseconds::zero(), remaining - lead);
    }

    // Absorb short wake-up jitter without rounding slow frames back to a 60 Hz boundary.
    double sample(double update_fraction) const {
        const double late_ticks = static_cast<double>(fraction_) * mission_tick_rate /
                                  (nanoseconds_per_second * smooth_frame_rate);
        constexpr double wake_tolerance = 0.002 * mission_tick_rate;
        return std::max(0.0, update_fraction - std::min(late_ticks, wake_tolerance));
    }

private:
    std::uint64_t fraction_ = 0;
    bool ready_ = true;
};

inline double motion_fraction(double fraction) {
    if (!std::isfinite(fraction) || fraction < 0 || fraction > 1) {
        throw std::runtime_error("Invalid motion interpolation fraction");
    }
    return fraction;
}

inline std::int64_t wrapped_difference(std::int64_t previous, std::int64_t current, std::int64_t period) {
    auto difference = (current - previous) % period;
    if (difference > period / 2) { difference -= period; }
    if (difference < -period / 2) { difference += period; }
    return difference;
}

inline MissionState interpolate_motion(const MissionState& previous, const MissionState& current, double fraction,
                                       const std::vector<std::int32_t>& presented_hits = {}) {
    motion_fraction(fraction);
    auto result = current;
    // Committed rendering consumes these flags before intermediate frames are drawn.
    constexpr int hit_flash_flag = 0x20000;
    for (auto slot : presented_hits) {
        const auto actor = std::find_if(result.entities.begin(), result.entities.end(),
            [slot](const auto& candidate) { return candidate.slot == slot; });
        if (actor != result.entities.end()) { actor->words[1] |= hit_flash_flag; }
    }
    if (current.tick - previous.tick != 1 || previous.player != current.player) { return result; }
    const auto& before_view = previous.orbit;
    auto& view = result.orbit;
    const bool ground_view = ground_vehicle(current.flight.craft) &&
                             previous.steering.aligning == current.steering.aligning;
    if (previous.flight.craft == current.flight.craft && (ground_view || (previous.camera_flight && current.camera_flight))) {
        const int yaw = before_view.offset(before_view.yaw), pitch = before_view.offset(before_view.pitch);
        const auto delta = wrapped_difference(yaw, view.offset(view.yaw), CameraOrbit::turn);
        // R3 resets immediately. Only blend ordinary stick motion and automatic return.
        if (std::abs(delta) <= CameraOrbit::turn / 16) {
            view = {yaw + static_cast<int>(std::lround(delta * fraction)),
                    pitch + static_cast<int>(std::lround((view.offset(view.pitch) - pitch) * fraction))};
        }
    }
    constexpr std::int64_t world_period = 1 << 23;
    constexpr std::int64_t angle_period = 512;
    constexpr std::int64_t maximum_motion_per_tick = 256 * 256;
    const EntityIndex earlier(previous), indices(current);
    for (auto& actor : result.entities) {
        const auto* found = earlier.find(actor.slot);
        if (!found) { continue; }
        const auto& before = found->words;
        auto& after = actor.words;
        // Player targeting resets the age counter without recycling the actor.
        if (before[26] != after[26] || (actor.slot != current.player && after[6] < before[6])) { continue; }
        // The Skimmer switches between land and water models without changing vehicles.
        if (before[19] != after[19] && after[26] != static_cast<int>(Behavior::ground_skimmer)) { continue; }
        const auto dx = wrapped_difference(before[7], after[7], world_period);
        const auto dz = wrapped_difference(before[9], after[9], world_period);
        const auto dy = std::int64_t(after[8]) - before[8];
        if (std::abs(dx) > maximum_motion_per_tick || std::abs(dy) > maximum_motion_per_tick ||
            std::abs(dz) > maximum_motion_per_tick) { continue; }
        for (int field : {7, 8, 9, 13, 14, 15}) {
            const auto period = field == 7 || field == 9 ? world_period : field == 13 ? angle_period : 0;
            const auto delta = period ? wrapped_difference(before[field], after[field], period) :
                                       std::int64_t(after[field]) - before[field];
            auto value = std::int64_t(before[field]) + std::llround(delta * fraction);
            if (period) { value = (value % period + period) % period; }
            after[field] = static_cast<std::int32_t>(value);
        }
    }
    // Keep spatial membership consistent when an interpolated actor crosses a cell.
    result.grid.fill(no_entity);
    auto tails = result.grid;
    tails.fill(no_entity);
    for (auto slot : current.grid) {
        while (slot != no_entity) {
            const auto index = indices.index(slot);
            auto& actor = result.entities[index];
            slot = current.entities[index].words[0];
            const auto cell = ((static_cast<std::uint32_t>(actor.words[9]) >> 17) & 63) * 64 +
                               ((static_cast<std::uint32_t>(actor.words[7]) >> 17) & 63);
            if (tails[cell] == no_entity) { result.grid[cell] = actor.slot; }
            else { result.entities[tails[cell]].words[0] = actor.slot; }
            tails[cell] = static_cast<int>(index);
            actor.words[0] = no_entity;
        }
    }
    const auto rotor_step = static_cast<std::int32_t>(current.landscape_clock.rotor - previous.landscape_clock.rotor);
    result.landscape_clock.rotor = previous.landscape_clock.rotor + static_cast<std::uint32_t>(std::llround(rotor_step * fraction));
    return result;
}

inline Camera interpolate_camera(const Camera& previous, const Camera& current, double fraction) {
    motion_fraction(fraction);
    auto result = current;
    if (previous.followed != current.followed || current.followed == no_entity) { return result; }
    constexpr double world_period = 32768.0;
    for (unsigned axis = 0; axis < 3; ++axis) {
        const auto blend = [&](float a, float b) {
            double delta = static_cast<double>(b) - a;
            if (axis != 1) { delta = std::remainder(delta, world_period); }
            return static_cast<float>(a + delta * fraction);
        };
        result.position[axis] = blend(previous.position[axis], current.position[axis]);
        result.target[axis] = blend(previous.target[axis], current.target[axis]);
    }
    result.tilt = static_cast<float>(previous.tilt + (current.tilt - previous.tilt) * fraction);
    return result;
}

}
