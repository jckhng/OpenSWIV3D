#include "native_input.hpp"
#include <algorithm>

namespace swiv3d::host {
namespace {
bool modifier(unsigned scan) {
    return scan == 0x2a || scan == 0x36 || scan == 0x1d || scan == 0x9d || scan == 0x38 || scan == 0xb8;
}
}

void NativeInput::push(InputSource source, unsigned scan, bool down) {
    const auto index = static_cast<std::size_t>(source);
    if (physical_.at(index).at(scan) == down) {
        return;
    }
    physical_[index][scan] = down;
    if (blocked_[index][scan]) {
        if (!down) {
            blocked_[index][scan] = false;
        }
        return;
    }
    edges_.push_back({source, scan, down});
}

NativeInput::Pending NativeInput::pending(InputDelivery delivery) const {
    Pending result{delivered_};
    KeyboardState changed{};
    bool pressed = false;
    for (const auto& edge : edges_) {
        const auto source = static_cast<std::size_t>(edge.source);
        bool before = false, after = false;
        for (std::size_t index = 0; index < result.states.size(); ++index) {
            before = before || result.states[index][edge.scan];
            after = after || (index == source ? edge.down : result.states[index][edge.scan]);
        }
        // Keep both edges of a tap observable. Menu dispatch reads one fresh key at a time.
        if (before != after) {
            if (changed[edge.scan] ||
                (delivery == InputDelivery::menu && after && !modifier(edge.scan) && pressed)) {
                break;
            }
            changed[edge.scan] = true;
            pressed = pressed || (after && !modifier(edge.scan));
        }
        result.states[source][edge.scan] = edge.down;
        ++result.count;
    }
    return result;
}

KeyboardState NativeInput::keys(InputDelivery delivery) const {
    const auto next = pending(delivery);
    KeyboardState result{};
    for (const auto& state : next.states) {
        for (std::size_t scan = 0; scan < result.size(); ++scan) {
            result[scan] = result[scan] || state[scan];
        }
    }
    return result;
}

void NativeInput::dispatched(InputDelivery delivery) {
    const auto next = pending(delivery);
    delivered_ = next.states;
    for (std::size_t count = 0; count < next.count; ++count) {
        edges_.pop_front();
    }
}

void NativeInput::reset(InputSource source, InputReset policy) {
    const auto index = static_cast<std::size_t>(source);
    blocked_.at(index) = policy == InputReset::wait_for_release ? physical_.at(index) : KeyboardState{};
    if (policy == InputReset::discard) {
        physical_[index].fill(false);
    }
    delivered_[index].fill(false);
    edges_.erase(std::remove_if(edges_.begin(), edges_.end(),
                                [source](const auto& edge) { return edge.source == source; }),
                 edges_.end());
}

void NativeInput::reset(InputReset policy) {
    for (std::size_t index = 0; index < physical_.size(); ++index) {
        reset(static_cast<InputSource>(index), policy);
    }
}

}
