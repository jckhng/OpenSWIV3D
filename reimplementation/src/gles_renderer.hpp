#pragma once

#include "swiv3d/mission.hpp"
#include "native_options.hpp"
#include <functional>
#include <string>

namespace swiv3d::host {

enum class GlProfile { embedded, desktop };

class GlesRenderer {
public:
    using Resolver = std::function<void*(const char*)>;
    GlesRenderer(Resolver resolver, GlProfile profile);
    ~GlesRenderer();
    void render(const MissionFrame& frame);
    void present(int width, int height, DisplayScaling scaling);
    std::vector<std::uint8_t> pixels() const;
    std::vector<std::uint16_t> depth() const;
    std::string driver() const;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

}
