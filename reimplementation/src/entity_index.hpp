#pragma once

#include "swiv3d/mission.hpp"
#include <stdexcept>

namespace swiv3d::detail {

// A frame can contain one player in addition to the fixed pool of object slots.
class EntityIndex {
public:
    explicit EntityIndex(const MissionState& state) : entities_(state.entities) {
        indices_.fill(no_entity);
        for (std::size_t i = 0; i < entities_.size(); ++i) {
            indices_.at(entities_[i].slot) = static_cast<int>(i);
        }
    }

    const EntityState* find(int slot) const {
        const int index = indices_.at(slot);
        return index == no_entity ? nullptr : &entities_[index];
    }

    const EntityState* at(int slot) const {
        return &entities_[index(slot)];
    }

    std::size_t index(int slot) const {
        const int index = indices_.at(slot);
        if (index == no_entity) {
            throw std::out_of_range("Missing entity slot");
        }
        return static_cast<std::size_t>(index);
    }

private:
    const std::vector<EntityState>& entities_;
    std::array<int, object_slots + 1> indices_;
};

}
