#include "hud.hpp"
#include "repair_guide.hpp"
#include "alpha.hpp"
#include "entity_index.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iomanip>
#include <map>
#include <sstream>
#include <stdexcept>

namespace swiv3d::detail {

namespace {

constexpr double pi = 3.14159265358979323846;
constexpr int angle_mask = 511;
constexpr std::uint32_t strings_id = 100;
constexpr std::uint32_t icons_id = 501;
constexpr std::uint32_t energy_id = 503;
constexpr std::uint32_t font_id = 507;
constexpr std::uint32_t widths_id = 508;
constexpr std::uint32_t map_dial_id = 510;
constexpr std::uint32_t map_shell_id = 511;
constexpr std::uint32_t map_arrow_id = 512;
constexpr std::size_t map_width = 64;
constexpr std::size_t energy_rows = 81;
constexpr std::size_t energy_columns = 5;
constexpr std::size_t energy_frame_bytes = plane_count * energy_rows * energy_columns;
constexpr int score_digits = 7;
constexpr int minimap_grid_radius = 4;
constexpr int minimap_marker_radius_squared = 600;

struct MapColumn { int skip, count; };
// Recovered PCSPEC_outmap viewport bounds, in logical 320x400 coordinates.
constexpr std::array<MapColumn, map_width> map_columns{{
    {0,0},{0,0},{0,0},{0,0},{0,0},{0,0},{0,0},{52,8},
    {44,25},{39,34},{36,41},{33,47},{30,52},{28,56},{26,60},{25,63},
    {23,67},{22,69},{20,72},{19,74},{18,77},{17,79},{16,80},{16,81},
    {15,83},{14,84},{14,85},{13,87},{13,87},{12,88},{12,89},{12,89},
    {12,89},{12,89},{12,89},{12,89},{12,89},{12,89},{12,89},{13,88},
    {13,87},{13,87},{14,85},{14,85},{15,83},{16,81},{16,81},{17,79},
    {18,77},{19,75},{21,71},{22,69},{23,67},{25,63},{26,61},{28,57},
    {31,52},{33,47},{36,41},{39,35},{44,25},{52,9},{0,0},{0,0}
}};

int shift(std::int64_t value, unsigned bits) {
    const auto divisor = std::int64_t{1} << bits;
    return static_cast<int>(value >= 0 ? value / divisor : -((-value + divisor - 1) / divisor));
}

int sine(int angle) { return static_cast<int>(std::round(256 * std::sin((angle & angle_mask) * 2 * pi / 512))); }
int cosine(int angle) { return sine(angle + 128); }

std::uint32_t word(const std::vector<std::uint8_t>& bytes, std::size_t offset) {
    return static_cast<std::uint32_t>(bytes.at(offset)) | static_cast<std::uint32_t>(bytes.at(offset + 1)) << 8 |
           static_cast<std::uint32_t>(bytes.at(offset + 2)) << 16 | static_cast<std::uint32_t>(bytes.at(offset + 3)) << 24;
}

std::size_t lookup(const std::vector<std::uint8_t>& bytes, std::size_t table, std::uint32_t key) {
    for (auto cursor = table; cursor + 8 <= bytes.size(); cursor += 8) {
        const auto candidate = word(bytes, cursor);
        if (candidate == key) {
            return word(bytes, cursor + 4);
        }
        if (candidate == UINT32_MAX) {
            break;
        }
    }
    throw std::runtime_error("Missing HUD string key");
}

enum class Align { left, center, right };

class Hud {
public:
    Hud(MissionFrame& frame, const Archive& globals, const FrontendState& request, const MissionState& state,
        const std::vector<std::uint8_t>& map, const std::vector<std::uint8_t>& alpha,
        const std::vector<std::uint8_t>& palette, MapMarkers markers = MapMarkers::normal,
        PresentationOptions options = {})
        : frame_(frame), request_(request), state_(state), map_(map), palette_(palette),
          presenter_(frame.pixels, alpha, AlphaDestination::ram, frame.size, frame.raster.get(),
                     {options.hud_scale, 0, 0, 0, 0, OverlayLayout::anchored}),
          markers_(markers), alpha_(alpha), options_(options), entities_(state) {
        for (auto id : {strings_id, icons_id, energy_id, font_id, widths_id, map_dial_id, map_shell_id, map_arrow_id}) {
            resources_.emplace(id, globals.load(id));
        }
    }

    void draw(int ground_aim, const RepairGuide* guide) {
        frame_.world_pixels = frame_.pixels;
        const auto& player = entities_.at(state_.player)->words;
        if (player[26] == static_cast<int>(Behavior::alien_intro)) {
            if (frame_.size.width > image_width) {
                text("Autopilot", 160, 350, Align::center);
            }
            frame_.objective_heading = hud_objective_heading(state_);
            frame_.stats_pixels = frame_.pixels;
            return;
        }
        if ((player[1] & 0x200) != 0) {
            inventory();
            std::ostringstream score;
            const auto value = static_cast<std::int64_t>(state_.display_score);
            if (value < 0) {
                score << '-';
            }
            score << std::setw(value < 0 ? score_digits - 1 : score_digits) << std::setfill('0') << (value < 0 ? -value : value);
            text(score.str(), 310, 400 - 30 * options_.text_scale / full_presentation_intensity,
                 Align::right);
            energy();
        }
        constexpr std::uint32_t title_updates = 80;
        if (state_.tick < title_updates) {
            const int available = 2 * (160 - 64 * options_.hud_scale / full_presentation_intensity - 8);
            text(string(200, request_.level), 160, 10, Align::center, available);
        }
        frame_.stats_pixels = frame_.pixels;
        minimap(ground_aim);
        if (state_.finish == FinishKind::none && state_.flight.control == PlayerControl::normal &&
            player[2] > 0 && player[26] != static_cast<int>(Behavior::demo_helicopter)) {
            if (options_.pickup_markers || options_.objective_guide) { navigation(guide); }
            if (guide && options_.repair_guide) { repair_cue(*guide); }
            if (state_.rules == RuleSet::arcade && state_.arcade.chain > 1) {
                const auto bonus = state_.arcade.bonus_percent();
                text(std::to_string(state_.arcade.chain) + " chain +" + std::to_string(bonus) + "%", 310,
                     400 - 58 * options_.text_scale / full_presentation_intensity, Align::right, 145);
            }
        }
    }

    void debug_coordinates(int counter) const {
        const auto& player = entities_.at(state_.player)->words;
        char coordinates[100];
        std::snprintf(coordinates,sizeof(coordinates),"(%d,%d:%d) gs=%d",shift(player[7],14),shift(player[9],14),
                      player[13] & angle_mask,counter);
        text(coordinates,160,0,Align::center);
    }

private:
    void inventory() const {
        const auto& weapon = state_.weapons;
        AlphaPresenter presenter(frame_.pixels, alpha_, AlphaDestination::ram, frame_.size,
                                 frame_.raster.get(),
                                 {options_.hud_scale, 0, 400, 0, 0, OverlayLayout::anchored});
        const int selected = weapon.requested;
        presenter.draw(resource(icons_id), 4, 354, selected == no_entity ? 0 : selected + 1);
        if (selected == no_entity) { return; }
        std::ostringstream ammunition;
        ammunition << 'x' << std::setw(2) << std::setfill('0') << weapon.ammunition.at(selected);
        const int label_x = 30 * options_.hud_scale / full_presentation_intensity;
        const int label_y =
            400 - 46 * std::max(options_.hud_scale, options_.text_scale) / full_presentation_intensity;
        const int score_left =
            310 - text_width("0000000") * options_.text_scale / full_presentation_intensity;
        const int available = score_left - label_x - 8;
        text(ammunition.str(), label_x, label_y, Align::left, available);
        text(string(100, selected), label_x, label_y + 18 * options_.text_scale / full_presentation_intensity,
             Align::left, available);
        constexpr int original_inventory_rows = 6;
        int visible = original_inventory_rows;
        if (options_.hud_scale != full_presentation_intensity) {
            const int map_bottom = 120 * options_.hud_scale / full_presentation_intensity + 8;
            const int minimum_y = 400 + (map_bottom - 400) * full_presentation_intensity / options_.hud_scale;
            visible = std::clamp((309 - minimum_y) / 40 + 1, 1, original_inventory_rows);
        }
        int y = 309, count = 0;
        for (int i = 1; i < 20; ++i) {
            const int slot = (selected + i) % 20;
            if (slot == 9 || slot == 19 || weapon.ammunition[slot] <= 0) { continue; }
            if (count < visible) {
                presenter.draw(resource(icons_id), 4, y, count == visible - 1 ? 21 : slot + 1,
                               AlphaIntensity::half);
                y -= 40;
            }
            ++count;
        }
    }

    const std::vector<std::uint8_t>& resource(std::uint32_t id) const { return resources_.at(id); }

    std::string string(std::uint32_t group, std::uint32_t key, std::uint32_t language) const {
        const auto& bytes = resource(strings_id);
        const auto start = lookup(bytes, lookup(bytes, 0, group + (language << 16)), key);
        const auto end = std::find(bytes.begin() + start, bytes.end(), 0);
        if (end == bytes.end()) {
            throw std::runtime_error("Unterminated HUD string");
        }
        return {bytes.begin() + start, end};
    }

    std::string string(std::uint32_t group, std::uint32_t key) const { return string(group, key, request_.language); }

    std::uint32_t glyph(unsigned char character) const {
        if (character < 127) {
            return character;
        }
        if (character == 127) {
            return 0;
        }
        const auto pages = string(2, 0, 99);
        return character + (pages.at(request_.language) - '0') * 128;
    }

    int text_width(const std::string& value) const {
        int width = 0;
        for (unsigned char character : value) {
            width += static_cast<int>(word(resource(widths_id), glyph(character) * 4));
        }
        return width;
    }

    void text(const std::string& value, int x, int y, Align alignment, int available = image_width) const {
        const int width = text_width(value);
        int scale = options_.text_scale;
        if ((options_.hud_scale != full_presentation_intensity || scale != full_presentation_intensity) &&
            width > 0) {
            scale = std::min(scale, std::max(1, available * full_presentation_intensity / width));
        }
        AlphaPresenter presenter(frame_.pixels, alpha_, AlphaDestination::ram, frame_.size,
                                 frame_.raster.get(), {scale, x, y, 0, 0, OverlayLayout::anchored});
        if (alignment == Align::center) {
            x -= width / 2;
        } else if (alignment == Align::right) {
            x -= width;
        }
        for (unsigned char character : value) {
            const auto index = glyph(character);
            presenter.draw(resource(font_id), x, y, index);
            x += static_cast<int>(word(resource(widths_id), index * 4));
        }
    }

    void energy() const {
        AlphaPresenter presenter(frame_.pixels, alpha_, AlphaDestination::ram, frame_.size,
                                 frame_.raster.get(),
                                 {options_.hud_scale, 312, 0, 0, 0, OverlayLayout::anchored});
        const auto& bytes = resource(energy_id);
        if (bytes.size() < energy_frame_bytes) {
            throw std::runtime_error("Truncated energy bar");
        }
        const auto& player = entities_.at(state_.player)->words;
        if (player[2] < 100 && (state_.landscape_clock.water & 31) >= 20) { return; }
        std::size_t cursor = static_cast<std::size_t>(state_.health_bar) * energy_frame_bytes;
        for (std::size_t plane = 0; plane < plane_count; ++plane) {
            for (std::size_t row = 0; row < energy_rows; ++row) {
                for (std::size_t column = 0; column < energy_columns; ++column) {
                    presenter.blend(292 + static_cast<int>(column * plane_count + plane),
                                    10 + static_cast<int>(row), bytes[cursor++]);
                }
            }
        }
    }

    void plot(int x, int y, std::uint32_t colour) const {
        if (x < 0 || x >= static_cast<int>(image_width) || y < 0 || y >= static_cast<int>(image_height)) {
            return;
        }
        presenter_.put(x, y, palette_.at(palette_bytes + colour));
    }

    void pair(int x, int y, std::uint32_t colour) const {
        plot(x, y, colour);
        plot(x, y - 1, colour);
    }

    void aim_line(int ground_aim) const {
        // Each mission has its own palette. Keep the sight legible over land and snow.
        int brightest = -1, darkest = 256;
        std::uint8_t ink = 0, shadow = 0;
        for (unsigned i = 0; i < palette_bytes; i += 3) {
            const auto rgb = frame_.palette.begin() + i;
            const auto range = std::minmax_element(rgb, rgb + 3);
            if (*range.first > brightest) {
                brightest = *range.first;
                ink = static_cast<std::uint8_t>(i / 3);
            }
            if (*range.second < darkest) {
                darkest = *range.second;
                shadow = static_cast<std::uint8_t>(i / 3);
            }
        }
        const int dx = sine(ground_aim), dz = cosine(ground_aim);
        if (state_.arcade.turret.target != no_entity) {
            const int x = 34 + shift(23 * dx, 8);
            const int y = 55 - shift(38 * dz, 8);
            for (int i = -3; i <= 3; ++i) {
                const int h = 2 * (3 - std::abs(i));
                for (int j = -h - 1; j <= h + 1; ++j) {
                    presenter_.put(x + i, y + j, std::abs(j) >= h ? shadow : ink);
                }
            }
        }
        for (int radius = 5; radius <= 19; radius += 2) {
            const int x = 34 + shift(radius * dx, 8);
            const int y = 55 - shift(shift(radius * dz, 8) * 427, 8);
            presenter_.put(x + 1, y + 1, shadow);
            presenter_.put(x + 1, y, shadow);
            presenter_.put(x, y, ink);
            presenter_.put(x, y - 1, ink);
        }
    }

    static int wrapped(int offset) { return ((offset + 16384) & 32767) - 16384; }

    static constexpr int pickup_lift = 60;

    template<class Draw>
    void world_marker(const EntityState& actor, int lift, Draw draw) const {
        constexpr int projection_bias = 25;
        const auto& target = actor.words;
        const auto& view = frame_.view_transform;
        const int dx = wrapped((target[7] >> 8) - view[0]), dy = (target[8] >> 8) + lift - view[1];
        const int dz = wrapped((target[9] >> 8) - view[2]);
        const auto dot = [&](int i) { return dx * view[i] + dy * view[i + 1] + dz * view[i + 2]; };
        const int depth = shift(dot(9), 8) + projection_bias;
        if (depth < 100) { return; }
        const int width = frame_.size.width, height = frame_.size.height;
        const int x = width / 2 - 1 + dot(3) / depth, y = height / 2 - 1 - dot(6) / depth;
        if (x < 0 || x >= width || y < 0 || y >= height) { return; }
        const int u = x * static_cast<int>(image_width) / width, v = y * static_cast<int>(image_height) / height;
        // The radar is anchored to the 4:3 artwork, even on a widescreen display.
        const int scale = options_.hud_scale;
        const int left = x * static_cast<int>(image_width) / artwork_width(frame_.size);
        const auto scaled = [scale](int value) { return value * scale / full_presentation_intensity; };
        if (left < scaled(72) && v < scaled(124)) { return; }
        if ((options_.objective_guide || options_.repair_guide) && left < scaled(140) &&
            v >= scaled(104) && v < scaled(128) + 20 * options_.text_scale / full_presentation_intensity) {
            return;
        }
        AlphaPresenter beacon(frame_.pixels, alpha_, AlphaDestination::ram, frame_.size, frame_.raster.get(),
                              {options_.hud_scale, u, v, 0, 0, OverlayLayout::anchored});
        draw(beacon, u, v);
    }

    void navigation(const RepairGuide* guide) const {
        const auto& player = entities_.at(state_.player)->words;
        constexpr int tile_size = 64, pickup_range = 10 * tile_size, objective_range = 20 * tile_size;
        const auto distance_squared = [&](const EntityState& actor) {
            const int dx = wrapped((actor.words[7] >> 8) - (player[7] >> 8));
            const int dz = wrapped((actor.words[9] >> 8) - (player[9] >> 8));
            return dx * dx + dz * dz;
        };
        const auto& palette = frame_.palette;
        int low = 1000, high = -1, gold = -1000;
        std::uint8_t shadow = 0, white = 0, yellow = 0;
        for (unsigned i = 0; i < palette_bytes; i += 3) {
            const int r = palette[i], g = palette[i + 1], b = palette[i + 2];
            const auto index = static_cast<std::uint8_t>(i / 3);
            if (r + g + b < low) { low = r + g + b; shadow = index; }
            if (r + g + b > high) { high = r + g + b; white = index; }
            if (r + g - b > gold) { gold = r + g - b; yellow = index; }
        }
        if (options_.pickup_markers) {
            for (const auto& actor : state_.entities) {
                const auto kind = static_cast<Behavior>(actor.words[26]);
                if (kind != Behavior::pickup && kind != Behavior::secret_pickup && kind != Behavior::arcade_repair) { continue; }
                if (actor.words[1] == 0 || actor.words[20] != 0 || (actor.words[1] & 0x2000) ||
                    (guide && actor.slot == guide->target) || distance_squared(actor) > pickup_range * pickup_range) { continue; }
                world_marker(actor, pickup_lift, [&](const AlphaPresenter& surface, int x, int y) {
                    for (int i = -3; i <= 3; ++i) {
                        const int row = y - 2 * std::abs(i);
                        for (int j = -2; j <= 2; ++j) {
                            surface.put(x + i, row + j, std::abs(j) == 2 ? shadow : white);
                        }
                    }
                });
            }
        }
        if (!options_.objective_guide || state_.objective_targets.empty()) { return; }
        // Follow the same active target as the original dial, including priority changes.
        const auto& goal = *entities_.at(state_.objective_targets.front().entity);
        if ((goal.words[1] & 0x2000) == 0 || (guide && guide->target == goal.slot)) { return; }
        const int squared = distance_squared(goal);
        if (!guide || !guide->critical) {
            const int tiles = static_cast<int>(std::ceil(std::sqrt(squared) / tile_size));
            const int y = 116 * options_.hud_scale / full_presentation_intensity;
            text("Goal " + std::to_string(tiles) + (tiles == 1 ? " tile" : " tiles"), 5, y, Align::left, 130);
        }
        if (squared > objective_range * objective_range) { return; }

        // Each original marker stores x, y and a frame index (-1 when absent).
        const auto& markers = frame_.target_markers;
        const int sight = state_.arcade.turret.target != no_entity ? state_.arcade.turret.target : player[22];
        if (markers[5] >= 0 || (markers[2] >= 0 && sight == goal.slot)) { return; }

        world_marker(goal, 0, [&](const AlphaPresenter& surface, int x, int y) {
            constexpr int radius = 3;
            for (int i = -radius; i <= radius; ++i) {
                const int delta = 2 * (radius - std::abs(i));
                for (int j = -2; j <= 2; ++j) {
                    const auto colour = std::abs(j) == 2 ? shadow : yellow;
                    surface.put(x + i, y + delta + j, colour);
                    surface.put(x + i, y - delta + j, colour);
                }
            }
        });
    }

    int radar_heading(int nose) const {
        return (state_.camera_flight ? state_.orbit.yaw / CameraOrbit::scale : nose) & 508;
    }

    void repair_cue(const RepairGuide& guide) const {
        const auto& player = entities_.at(state_.player)->words;
        const auto& palette = frame_.palette;
        int green = -1000, dark = 1000, light = -1;
        std::uint8_t ink = 0, outline = 0, highlight = 0;
        for (unsigned i = 0; i < palette_bytes; i += 3) {
            const int r = palette[i], g = palette[i + 1], b = palette[i + 2];
            // Some terrain palettes have bright yellow but only muted greens.
            const int score = g + 4 * (g - std::max(r, b));
            if (score > green) { green = score; ink = static_cast<std::uint8_t>(i / 3); }
            if (r + g + b < dark) { dark = r + g + b; outline = static_cast<std::uint8_t>(i / 3); }
            if (std::min({r, g, b}) > light) {
                light = std::min({r, g, b});
                highlight = static_cast<std::uint8_t>(i / 3);
            }
        }
        const int yaw = radar_heading(player[13]);
        const double length = std::max(1.0, std::hypot(guide.dx, guide.dz));
        const double right = (guide.dx * cosine(yaw) - guide.dz * sine(yaw)) / (256 * length);
        const double ahead = (guide.dx * sine(yaw) + guide.dz * cosine(yaw)) / (256 * length);
        const bool pulse = guide.critical && options_.flashes > 0 && state_.tick % mission_tick_rate < mission_tick_rate / 2;
        const auto cross = [&](const AlphaPresenter& surface, int cx, int cy) {
            for (int y = -8; y <= 8; ++y) {
                for (int x = -5; x <= 5; ++x) {
                    const int u = std::abs(x), v = std::abs(y);
                    if (u > 3 && v > 5) { continue; }
                    const bool rim = (u <= 2 && v <= 7) || (u <= 4 && v <= 3);
                    const bool fill = (u <= 1 && v <= 5) || (u <= 3 && v <= 2);
                    const bool lit = pulse && (u == 0 || v == 0);
                    surface.put(cx + x, cy + y, !rim ? outline : fill && !lit ? ink : highlight);
                }
            }
        };
        cross(presenter_, 34 + static_cast<int>(std::lround(17 * right)),
              55 - static_cast<int>(std::lround(28 * ahead)));
        if (guide.critical) {
            const int y = 116 * options_.hud_scale / full_presentation_intensity;
            text(std::to_string(guide.tiles) + (guide.tiles == 1 ? " tile" : " tiles"), 5, y, Align::left, 85);
        }

        constexpr int beacon_tiles = 12;
        if (guide.tiles <= beacon_tiles) { world_marker(*entities_.at(guide.target), pickup_lift, cross); }
    }

    void minimap(int ground_aim) {
        const auto& player = entities_.at(state_.player)->words;
        const int heading = hud_objective_heading(state_);
        frame_.objective_heading = heading;
        const int yaw = radar_heading(player[13]);
        const int s = sine(yaw), c = cosine(yaw);
        const int step_x = shift(s * -154, 8), step_z = shift(c * -154, 8);
        const int start_x = step_x * -55 + shift(player[7], 7);
        const int start_z = step_z * -55 + shift(player[9], 7);
        const auto delta = static_cast<std::uint32_t>(step_z) * 65536 + (static_cast<std::uint32_t>(step_x) & 65535);
        for (std::size_t x = 0; x < map_width; ++x) {
            auto source = static_cast<std::uint32_t>(start_z + s * (34 - static_cast<int>(x))) * 65536 +
                          (static_cast<std::uint32_t>(start_x + c * (static_cast<int>(x) - 34)) & 65535);
            source += delta * map_columns[x].skip;
            for (int row = 0; row < map_columns[x].count; ++row) {
                source += delta;
                const auto address = ((source >> 23) & 511) * map_side + ((source >> 7) & 511);
                presenter_.put(static_cast<int>(x), map_columns[x].skip + row, map_.at(address));
            }
        }
        std::vector<const EntityState*> markers;
        const int cell_x = shift(player[7], 17), cell_z = shift(player[9], 17);
        for (int z = cell_z - minimap_grid_radius; z <= cell_z + minimap_grid_radius; ++z) {
            for (int x = cell_x - minimap_grid_radius; x <= cell_x + minimap_grid_radius; ++x) {
                auto slot = state_.grid[(z & 63) * 64 + (x & 63)];
                while (slot != no_entity) {
                    const auto* entity = entities_.at(slot);
                    markers.push_back(entity);
                    slot = entity->words[0];
                }
            }
        }
        const auto relative = [&](const EntityState& entity) {
            const int dx = shift(entity.words[7] - player[7], 13), dz = shift(entity.words[9] - player[9], 13);
            return std::pair<int, int>{shift(dx * c - dz * s, 10), shift(s * dx + c * dz, 10)};
        };
        for (auto it = markers.rbegin(); it != markers.rend(); ++it) {
            const auto& entity = **it;
            const auto flags = entity.words[1] & 0x787f;
            int colour = -1;
            if (flags == 1) {
                colour = 0x147f;
            } else if (flags == 7 || flags == 0x17) {
                colour = 0x47f;
            } else if (flags == 0x41) {
                constexpr int colours[]{0x17f, 0x17f, 0, 0};
                colour = colours[entity.words[6] & 3];
            } else if (flags == 0x1001 || flags == 0x1003 || flags == 0x1013 || flags == 0x1023 || flags == 0x1033) {
                colour = 0x107f;
            }
            const auto [x, z] = relative(entity);
            if (colour == -1 && markers_ == MapMarkers::debug) { colour = 0x157f; }
            if (colour >= 0 && x * x + z * z < minimap_marker_radius_squared) {
                pair(x + 34, 55 - shift(z * 427, 8), colour);
            }
        }
        for (const auto& objective : state_.objective_targets) {
            const auto [x, z] = relative(*entities_.at(objective.entity));
            if (x * x + z * z >= minimap_marker_radius_squared) {
                continue;
            }
            const auto colour = objective.priority == state_.objective_targets.front().priority ? 0x107f : 0x17f;
            const int y = shift(z * 427, 8);
            pair(x + 31, 52 - y, colour);
            pair(x + 33, 52 - y, colour);
            pair(x + 32, 51 - y, colour);
            pair(x + 32, 53 - y, colour);
        }
        const auto& turret = state_.arcade.turret;
        if (turret.target != no_entity || turret.bearing != 0) {
            aim_line(turret.bearing);
        } else if (ground_aim != 0) {
            aim_line(ground_aim);
        }
        const auto direction = shift(-yaw, 2);
        presenter_.draw(resource(map_arrow_id), 0, 0, shift(-(yaw - heading), 2) & 127);
        presenter_.draw(resource(map_dial_id), 0, 0, direction & 31);
        presenter_.draw(resource(map_shell_id), 0, 0, direction & 127);
    }

    MissionFrame& frame_;
    const FrontendState& request_;
    const MissionState& state_;
    const std::vector<std::uint8_t>& map_;
    const std::vector<std::uint8_t>& palette_;
    AlphaPresenter presenter_;
    MapMarkers markers_;
    const std::vector<std::uint8_t>& alpha_;
    PresentationOptions options_;
    std::map<std::uint32_t, std::vector<std::uint8_t>> resources_;
    EntityIndex entities_;
};

}

int hud_objective_heading(const MissionState& state) {
    const auto entity = [&](int slot) -> const EntityState& {
        const auto found = std::find_if(state.entities.begin(),state.entities.end(),[slot](const auto& actor) { return actor.slot == slot; });
        if (found == state.entities.end()) { throw std::runtime_error("HUD references an absent actor"); }
        return *found;
    };
    const auto& player = entity(state.player).words;
    int heading = state.objective_heading;
    if (state.objective_targets.empty()) {
        heading += 8;
    } else {
        const auto& objective = entity(state.objective_targets.front().entity).words;
        const int dx = shift(objective[7] - player[7], 8), dz = shift(objective[9] - player[9], 8);
        int best = -99999999;
        constexpr int candidate_offsets[]{0, -4, 4, -170, 170};
        for (int i = 0; i < 5; ++i) {
            const auto candidate = heading + candidate_offsets[i];
            const auto product = sine(candidate) * dx + cosine(candidate) * dz;
            if (product > best) {
                best = product;
                heading = candidate + (i == 3 ? 162 : i == 4 ? -162 : 0);
            }
        }
    }
    return heading;
}

void draw_initial_hud(MissionFrame& frame, const Archive& globals, const FrontendState& request,
                      const MissionState& state, const std::vector<std::uint8_t>& map,
                      const std::vector<std::uint8_t>& alpha, const std::vector<std::uint8_t>& palette,
                      MapMarkers markers, PresentationOptions options, int ground_aim, const RepairGuide* guide) {
    Hud(frame, globals, request, state, map, alpha, palette, markers, options).draw(ground_aim, guide);
}

void draw_debug_coordinates(MissionFrame& frame, const Archive& globals, const MissionState& state,
                            const std::vector<std::uint8_t>& alpha, int counter,
                            PresentationOptions options) {
    Hud(frame, globals, {}, state, {}, alpha, {}, MapMarkers::normal, options).debug_coordinates(counter);
}

}
