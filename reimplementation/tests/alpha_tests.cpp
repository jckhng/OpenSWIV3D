#include "../src/alpha.hpp"

#include <iostream>
#include <stdexcept>

namespace {

void require(bool value, const char* message) {
    if (!value) {
        throw std::runtime_error(message);
    }
}

void test_fitted_glyph() {
    using namespace swiv3d;
    std::vector<std::uint8_t> table(65536);
    for (std::size_t index = 0; index < table.size(); ++index) {
        table[index] = static_cast<std::uint8_t>(index >> 8);
    }
    const auto size = render_size(RenderResolution::r640x480);
    std::vector<std::uint8_t> actual(size.width * size.height), expected(actual.size());
    const detail::OverlayTransform transform{125, 0, 0, 80, -200};
    detail::AlphaPresenter presenter(actual, table, detail::AlphaDestination::ram, size, nullptr, transform);
    presenter.draw({4, 0, 0, 0, 0, 0x11, 0xff, 0, 0x12, 0xff, 0, 0x13, 0xff, 0, 0x14, 0xff}, -3, 410, 0);
    detail::OverlaySurface surface(expected, size, nullptr, transform);
    for (int column = 0; column < 4; ++column) {
        surface.put(-3 + column, 410, static_cast<std::uint8_t>(column + 1));
    }
    require(actual == expected &&
                std::any_of(actual.begin(), actual.end(), [](auto value) { return value != 0; }),
            "Fitted artwork clipped or wrapped at the original planar page boundary");
}

void test_anchored_artwork() {
    using namespace swiv3d;
    std::vector<std::uint8_t> table(65536);
    for (std::size_t index = 0; index < table.size(); ++index) {
        table[index] = static_cast<std::uint8_t>((index >> 8) ^ (index & 255));
    }
    auto assets = std::make_shared<detail::RasterAssets>();
    for (auto resolution :
         {RenderResolution::original, RenderResolution::r640x480, RenderResolution::r1280x960}) {
        const auto size = render_size(resolution);
        for (int scale : {100, 125, 150}) {
            for (auto anchor : {std::array<int, 2>{0, 0}, {312, 0}, {0, 400}, {160, 200}}) {
                std::vector<std::uint8_t> pixels(size.width * size.height, 7), empty;
                detail::RasterScene scene(size, assets);
                const detail::OverlayTransform transform{scale, anchor[0], anchor[1], -3, 5};
                detail::AlphaPresenter cpu(pixels, table, detail::AlphaDestination::ram, size, nullptr,
                                           transform);
                detail::AlphaPresenter gpu(empty, table, detail::AlphaDestination::ram, size, &scene,
                                           transform);
                for (auto* presenter : {&cpu, &gpu}) {
                    presenter->blend_box(0, 0, 100, 130, 3);
                    presenter->put(319, 399, 12);
                    presenter->blend(292, 10, 5);
                }
                scene.finish();
                std::vector<std::uint8_t> expected(size.width * size.height, 7);
                for (const auto& span : scene.spans()) {
                    require(span.x >= 0 && span.y >= 0 && span.x + span.width <= size.width &&
                                span.y + span.height <= size.height,
                            "Anchored overlay emitted an unclipped command");
                    for (int y = span.y; y < span.y + span.height; ++y) {
                        for (int x = span.x; x < span.x + span.width; ++x) {
                            auto& pixel = expected[y * size.width + x];
                            pixel = span.operation == detail::RasterOp::lookup
                                        ? table[span.source * 256 + pixel]
                                        : static_cast<std::uint8_t>(span.source);
                        }
                    }
                }
                require(pixels == expected, "Anchored software and command overlays differ");
            }
        }
    }
}

void test_unaligned_planes() {
    std::vector<std::uint8_t> table(65536);
    for (std::size_t code = 0; code < 256; ++code) {
        for (std::size_t background = 0; background < 256; ++background) {
            table[code * 256 + background] = static_cast<std::uint8_t>(code ^ background);
        }
    }
    const std::vector<std::uint8_t> image{4,0,0,0, 0,0x11,0xff, 1,0x12,0xff, 2,0x13,0xff, 3,0x14,0xff};
    constexpr std::uint8_t background = 7;
    constexpr std::uint8_t codes[]{1, 18, 35, 52};
    for (int origin = 0; origin < 4; ++origin) {
        std::vector<std::uint8_t> pixels(swiv3d::image_width * swiv3d::image_height, background);
        swiv3d::detail::AlphaPresenter presenter(pixels, table);
        presenter.draw(image, origin, 10, 0);
        for (int x = 0; x < 12; ++x) {
            const auto expected = x >= origin && x < origin + 4 ? codes[x - origin] ^ background : background;
            require(pixels[10 * swiv3d::image_width + x] == expected, "Unaligned alpha plane wrap changed glyph position or blending");
        }
        require(pixels[9 * swiv3d::image_width] == background, "Alpha run crossed its row origin");
    }
}

void test_skips_and_truncation() {
    std::vector<std::uint8_t> table(65536);
    for (std::size_t i = 0; i < table.size(); ++i) {
        table[i] = static_cast<std::uint8_t>(i >> 8);
    }
    std::vector<std::uint8_t> pixels(swiv3d::image_width * swiv3d::image_height);
    const std::vector<std::uint8_t> image{4,0,0,0, 0,0x82,0x11,0x80,77,0,0x12,0xff, 0xff,0xff,0xff};
    swiv3d::detail::AlphaPresenter presenter(pixels, table);
    presenter.draw(image, 0, 0, 0);
    require(pixels[8] == 1 && pixels[swiv3d::image_width] == 2, "Alpha short/long skip units changed");
    bool rejected = false;
    try {
        presenter.draw({4,0,0,0,0x80}, 0, 0, 0);
    } catch (const std::out_of_range&) {
        rejected = true;
    }
    require(rejected, "Truncated alpha skip accepted");
}

void test_half_intensity_preserves_group() {
    std::vector<std::uint8_t> table(65536);
    for (std::size_t i = 0; i < table.size(); ++i) { table[i] = static_cast<std::uint8_t>(i >> 8); }
    std::vector<std::uint8_t> pixels(swiv3d::image_width * swiv3d::image_height);
    swiv3d::detail::AlphaPresenter presenter(pixels, table);
    presenter.draw({4,0,0,0,3,0x1f,0xff,0xff,0xff,0xff}, 0,0,0, swiv3d::detail::AlphaIntensity::half);
    require(pixels[0] == 0x37, "Half-intensity icon shifted its alpha group instead of its low nibble");
}

void test_scaled_artwork() {
    using namespace swiv3d;
    std::vector<std::uint8_t> table(65536);
    for (std::size_t i = 0; i < table.size(); ++i) { table[i] = static_cast<std::uint8_t>((i >> 8) ^ (i & 255)); }
    for (auto resolution : {RenderResolution::r640x480, RenderResolution::r1280x960}) {
        const auto size = render_size(resolution);
        std::vector<std::uint8_t> pixels(static_cast<std::size_t>(size.width) * size.height, 7);
        detail::AlphaPresenter presenter(pixels, table, detail::AlphaDestination::ram, size);
        presenter.put(319, 399, 12);
        presenter.blend(0, 0, 3);
        for (int y = 0; y < size.height; ++y) {
            for (int x = 0; x < size.width; ++x) {
                const auto expected = x < size.width / 320 && y < size.height / 400 ? 4 :
                    x >= 319 * size.width / 320 && y >= 399 * size.height / 400 ? 12 : 7;
                require(pixels[static_cast<std::size_t>(y) * size.width + x] == expected,
                        "Scaled artwork shifted its logical origin, clipped a border or blended outside its coverage");
            }
        }
    }
}

void test_box_commands() {
    using namespace swiv3d;
    auto assets = std::make_shared<detail::RasterAssets>();
    std::vector<std::uint8_t> table(65536), pixels;
    for (const auto size : {FrameSize{}, FrameSize{640, 480}, FrameSize{1280, 960}, FrameSize{321, 401}}) {
        detail::RasterScene scene(size, assets);
        detail::AlphaPresenter presenter(pixels, table, detail::AlphaDestination::ram, size, &scene);
        presenter.blend_box(3, 4, 10, 9, 7);
        scene.finish();
        require(scene.spans().size() == 1, "A menu box emitted per-pixel GPU commands");
        const auto& span = scene.spans().front();
        require(span.x == 3 * size.width / 320 && span.y == 4 * size.height / 400 &&
                    span.width == 11 * size.width / 320 - span.x && span.height == 9 * size.height / 400 - span.y,
                "A menu box changed inclusive-right or exclusive-bottom scaling");
        const auto before = scene.spans().size();
        presenter.blend_box(10, 4, 3, 9, 7);
        presenter.blend_box(3, 9, 10, 4, 7);
        presenter.blend_box(-10, -10, -1, 0, 7);
        presenter.blend_box(320, 400, 330, 410, 7);
        require(scene.spans().size() == before, "An empty or clipped menu box emitted commands");
    }
}

void test_video_read_plane() {
    std::vector<std::uint8_t> table(65536);
    for (std::size_t i = 0; i < table.size(); ++i) { table[i] = static_cast<std::uint8_t>((i >> 8) + (i & 255)); }
    std::vector<std::uint8_t> pixels(swiv3d::image_width * swiv3d::image_height);
    pixels[0] = 10; pixels[1] = 20; pixels[2] = 30; pixels[3] = 40;
    swiv3d::detail::AlphaPresenter presenter(pixels, table, swiv3d::detail::AlphaDestination::video);
    presenter.draw({4,0,0,0,0x11,0xff,0x11,0xff,0x11,0xff,0x11,0xff}, 0,0,0);
    require(pixels[0] == 11 && pixels[1] == 12 && pixels[2] == 12 && pixels[3] == 12,
            "Video alpha stopped reading plane zero or lost prior plane writes");
}

}

int main() {
    try {
        {
            const swiv3d::FrameSize size{1280, 720};
            std::vector<std::uint8_t> pixels(size.width * size.height);
            swiv3d::detail::OverlaySurface surface(pixels, size);
            surface.put(0, 10, 7);
            require(pixels[18 * 1280 + 160] == 7 && pixels[18 * 1280] == 0 && pixels[18 * 1280 + 163] == 0,
                    "Widescreen artwork lost its 4:3 shape and centred safe area");
        }
        {
            const swiv3d::FrameSize size{1280, 720};
            std::vector<std::uint8_t> pixels(size.width * size.height);
            swiv3d::detail::OverlaySurface surface(
                pixels, size, nullptr, {100, 320, 0, 0, 0, swiv3d::detail::OverlayLayout::anchored});
            surface.put(319, 10, 7);
            require(pixels[18 * 1280 + 1277] == 7 && pixels[18 * 1280 + 1276] == 0,
                    "Widescreen HUD anchor failed to follow the right screen edge");
            require(swiv3d::display_aspect({320, 400}).width == 4 &&
                        swiv3d::display_aspect(size).width == 1280,
                    "Display aspect lost its source frame shape");
        }
        test_fitted_glyph();
        test_anchored_artwork();
        test_unaligned_planes();
        test_skips_and_truncation();
        test_half_intensity_preserves_group();
        test_video_read_plane();
        test_box_commands();
        test_scaled_artwork();
        std::cout << "Alpha presenter tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
