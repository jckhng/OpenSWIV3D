#pragma once

#include <cstdint>
#include <initializer_list>
#include <stdexcept>

namespace swiv3d::detail {

constexpr int full_output_volume = 100;

struct OutputLevels {
    int master = full_output_volume;
    int music = full_output_volume;
    int effects = full_output_volume;
};

inline void validate_output_levels(const OutputLevels& levels) {
    for (int value : {levels.master, levels.music, levels.effects}) {
        if (value < 0 || value > full_output_volume) {
            throw std::runtime_error("Native output volume must be between 0 and 100");
        }
    }
}

inline std::int64_t output_sum(std::int64_t effects, std::int64_t music, const OutputLevels& levels) {
    validate_output_levels(levels);
    return (effects * levels.effects + music * levels.music) * levels.master /
        (full_output_volume * full_output_volume);
}

}
