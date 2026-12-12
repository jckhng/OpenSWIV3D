#pragma once

#include "swiv3d/mission.hpp"
#include <deque>

namespace swiv3d::host {

enum class InputSource : std::size_t { keyboard, controller, text, count };
enum class InputDelivery { gameplay, menu };
enum class InputReset { discard, wait_for_release };

class NativeInput {
public:
    void push(InputSource source, unsigned scan, bool down);
    KeyboardState keys(InputDelivery delivery) const;
    void dispatched(InputDelivery delivery);
    void reset(InputReset policy);
    void reset(InputSource source, InputReset policy);

private:
    using States = std::array<KeyboardState, static_cast<std::size_t>(InputSource::count)>;
    struct Edge {
        InputSource source;
        unsigned scan;
        bool down;
    };
    struct Pending {
        States states;
        std::size_t count = 0;
    };
    Pending pending(InputDelivery delivery) const;
    States physical_{}, blocked_{}, delivered_{};
    std::deque<Edge> edges_;
};

}
