#include "../src/suspend.hpp"
#include "../src/replay.hpp"
#include "../src/state_types.hpp"
#include "../src/atomic_file.hpp"
#include "../src/checkpoint.hpp"
#include "level_fixture.hpp"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
#include <iomanip>
#include <iterator>

namespace {
using namespace swiv3d;
using namespace swiv3d::detail;
void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}
std::vector<std::uint8_t> read(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    require(static_cast<bool>(input), "Cannot read suspend test output");
    return {std::istreambuf_iterator<char>(input), {}};
}
template <class Operation> void rejects(Operation operation) {
    bool rejected = false;
    try {
        operation();
    } catch (const std::exception&) {
        rejected = true;
    }
    require(rejected, "Invalid suspend operation succeeded");
}
void replay_test(const std::filesystem::path& game, const std::filesystem::path& startup,
                 const std::filesystem::path& output) {
    require(std::filesystem::create_directory(output), "Replay test output must be fresh");
    auto session = start_mission(game, startup);
    RenderTiming timing;
    timing.counter_reset = FrameCounterReset::event_loop_end;
    timing.output = RenderOutput::feedback;
    timing.frames_per_second = mission_tick_rate;
    render_session(session, timing);
    ReplayBuffer clip;
    clip.rendered(session, {}, mission_tick_rate);
    const auto path = output / "last.osr";
    const auto settings = output / "settings.ini";
    rejects([&] { clip.save(session, path, settings); });
    for (int tick = 0; tick < 2450; ++tick) {
        KeyboardState keys{};
        keys[0x39] = tick % 7 < 2;
        DeviceInput pad;
        pad.joystick_connected = true;
        pad.stick_layout = StickLayout::twin;
        pad.ground = GroundControls::aim;
        pad.joystick = {0, 0, tick % 10 < 5 ? -45 : 45};
        clip.input(keys, pad);
        advance_session(session, keys, pad);
        if (tick % 5 == 0) { continue; }
        session.mission->finish_event_loop();
        render_session(session, timing, keys);
        clip.rendered(session, keys, mission_tick_rate);
    }
    rejects([&] { clip.save(session, settings, settings); });
    clip.save(session, path, settings);
    const auto ticks = play_replay(game, path);
    require(ticks == 1250, "Replay rotation lost or duplicated input");
    const auto run = output / "mission.osr";
    clip.save(session, run, settings, ReplayScope::mission);
    require(play_replay(game, run) == 2450, "Full mission replay lost its first segment");
    auto arcade = start_mission(game, startup, {}, MoviePlayback::skip, RuleSet::arcade);
    render_session(arcade, timing);
    ReplayBuffer arcade_clip;
    arcade_clip.rendered(arcade, {}, mission_tick_rate);
    for (int i = 0; i < 160; ++i) {
        KeyboardState keys{};
        keys[0x39] = true;
        arcade_clip.input(keys, {});
        advance_session(arcade, keys);
        arcade.mission->finish_event_loop();
        render_session(arcade, timing, keys);
        arcade_clip.rendered(arcade, keys, mission_tick_rate);
    }
    const auto arcade_path = output / "arcade.os3";
    save_suspend(arcade, arcade_path);
    auto restored = resume_session(arcade, arcade_path);
    require(restored.mission->state().rules == RuleSet::arcade &&
                capture_session(restored) == capture_session(arcade), "Arcade recovery lost simulation state");
    rejects([&] { resume_session(session, arcade_path); });
    const auto vanilla_path = output / "classic.os3";
    save_suspend(session, vanilla_path);
    rejects([&] { resume_session(arcade, vanilla_path); });
    const auto recorded = output / "arcade.osr";
    arcade_clip.save(arcade, recorded, settings, ReplayScope::mission);
    require(play_replay(game, recorded, {}, [](const auto& playback, int) {
        return playback.mission->state().rules == RuleSet::arcade;
    }) == 160, "Arcade replay lost rules");
    restart_mission(arcade, timing);
    require(arcade.mission->state().rules == RuleSet::arcade && arcade.mission->state().arcade.chain == 0,
            "Arcade restart retained streak or changed rules");
    require(play_replay(game, path, {}, [](auto&, int) { return false; }) == 0, "Replay cancellation failed");
    auto broken = read(run);
    broken[broken.size() / 2] ^= 1;
    save_atomic_file(output / "broken-run.osr", broken);
    rejects([&] { play_replay(game, output / "broken-run.osr"); });
    auto data = read(path);
    data.back() ^= 1;
    save_atomic_file(output / "corrupt.osr", data);
    rejects([&] { play_replay(game, output / "corrupt.osr"); });
}

void basic() {
    ReplayEvent sample;
    sample.keys[0xcd] = sample.keys[0x39] = true;
    sample.devices.joystick_connected = true;
    sample.devices.stick_layout = StickLayout::twin;
    sample.devices.ground = GroundControls::aim;
    sample.devices.joystick = {-128, 0, 128};
    sample.devices.turret = {-100, true, HelicopterControls::camera};
    std::vector<std::uint8_t> encoded;
    StateArchive pack(encoded, StateMode::save);
    pack(sample);
    ReplayEvent decoded;
    StateArchive unpack(encoded, StateMode::load);
    unpack(decoded);
    unpack.finish();
    require(decoded.devices.turret.helicopter == HelicopterControls::camera &&
                decoded.devices.turret.scope == CameraScope::all, "Replay lost camera flight");
    require(decoded.devices.turret.forward == -100 && decoded.devices.turret.reset, "Replay lost turret input");
    require(decoded.keys == sample.keys && decoded.devices.joystick == sample.devices.joystick &&
            decoded.devices.ground == GroundControls::aim, "Replay input changed in storage");
    for (auto scope : {CameraScope::all, CameraScope::buggy_and_helicopter}) {
        for (auto flight : {HelicopterControls::standard, HelicopterControls::camera}) {
            sample.devices.ground = GroundControls::camera;
            sample.devices.turret = {0, false, flight, scope};
            std::vector<std::uint8_t> record;
            StateArchive save(record, StateMode::save);
            save(sample);
            ReplayEvent restored;
            StateArchive readback(record, StateMode::load);
            readback(restored);
            readback.finish();
            require(restored.devices.turret.scope == scope && restored.devices.turret.helicopter == flight,
                    "Centred sticks changed the recorded camera scheme");
        }
    }
    std::vector<std::uint8_t> bytes;
    std::int32_t signed_value = INT32_MIN;
    std::uint64_t unsigned_value = UINT64_MAX;
    float coordinate = -12.5f;
    bool held = true;
    std::optional<std::uint32_t> epoch = 99;
    std::vector<std::uint8_t> raw{1, 0, 255};
    StateArchive writer(bytes, StateMode::save);
    writer(signed_value, unsigned_value, coordinate, held, epoch, raw);
    signed_value = 0;
    unsigned_value = 0;
    coordinate = 0;
    held = false;
    epoch.reset();
    raw.clear();
    StateArchive reader(bytes, StateMode::load);
    reader(signed_value, unsigned_value, coordinate, held, epoch, raw);
    reader.finish();
    require(signed_value == INT32_MIN && unsigned_value == UINT64_MAX && coordinate == -12.5f && held &&
                epoch == 99 && raw == std::vector<std::uint8_t>({1, 0, 255}),
            "Portable suspend codec lost a field");
    bytes.pop_back();
    rejects([&] {
        StateArchive broken(bytes, StateMode::load);
        broken(signed_value, unsigned_value, coordinate, held, epoch, raw);
    });
    const auto directory =
        std::filesystem::temp_directory_path() /
        std::filesystem::path("openswiv3d-suspend-test-" +
                              std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(directory);
    const auto slot = directory / "suspend.os3";
    const std::vector<std::uint8_t> original{3, 1, 4, 1, 5};
    save_atomic_file(slot, original);
    {
        AtomicFile interrupted(slot);
        interrupted.write({0, 0, 0});
    }
    require(read(slot) == original, "An abandoned atomic write replaced the previous suspend");
    rejects([&] { validate_atomic_destination(slot, {slot}); });
    const auto blocked = directory / "blocked.os3";
    std::filesystem::create_directory(blocked);
    rejects([&] { save_atomic_file(blocked, {9}); });
    require(read(slot) == original, "A failed atomic replacement changed another suspend");
    for (const auto& item : std::filesystem::directory_iterator(directory)) {
        require(item.path().filename().string().find(".tmp.") == std::string::npos,
                "Atomic writer left an owned temporary file");
    }
    DiscFingerprint disc(slot);
    require(disc.hash(slot) == state_fingerprint(original) && disc.ready(), "Background disc scan failed");
    const auto stamp = std::filesystem::last_write_time(slot);
    save_atomic_file(slot, {3, 1, 4, 1, 6});
    std::filesystem::last_write_time(slot, stamp + std::chrono::seconds(5));
    require(disc.hash(slot) == file_fingerprint(slot), "Reused a changed CD image");
    save_atomic_file(slot, {1, 2});
    std::filesystem::last_write_time(slot, stamp);
    require(disc.hash(slot) == file_fingerprint(slot), "Reused a resized CD image");
    std::filesystem::remove(slot);
    std::filesystem::remove(blocked);
    std::filesystem::remove(directory);
}

MissionFrame step(MissionSession& session, std::vector<std::int16_t>& pcm) {
    const auto tick = session.mission->state().tick;
    KeyboardState keys{};
    keys[0xc8] = tick % 40 < 20;
    keys[0xcb] = tick % 60 < 15;
    keys[0x39] = tick % 20 < 12;
    keys[0x32] = tick % 30 < 15;
    if (!session.previous_state) {
        session.previous_state = std::make_unique<MissionState>();
    }
    *session.previous_state = session.mission->state();
    session.mission->finish_event_loop();
    advance_session(session, keys);
    RenderTiming timing;
    timing.counter_reset = FrameCounterReset::event_loop_end;
    auto frame = render_session(session, timing);
    const auto samples = mix_session_device(session, 1177 + (tick % 7));
    pcm.insert(pcm.end(), samples.begin(), samples.end());
    session.clock.elapse(25000000 + tick % 13);
    session.clock.drain();
    session.clock.drain_audio();
    session.clock.dispatched();
    session.clock.rendered();
    return frame;
}
void outputs(MissionSession& session, const std::filesystem::path& directory) {
    std::filesystem::create_directories(directory);
    std::vector<std::int16_t> pcm;
    MissionFrame frame;
    for (unsigned tick = 0; tick < 80; ++tick) {
        frame = step(session, pcm);
    }
    checkpoint(*session.mission, frame, directory / "frame");
    save_suspend(session, directory / "after.os3");
    RenderTiming effects;
    effects.pass = RenderPass::preview;
    effects.combat_effects = CombatEffectQuality::high;
    effects.lighting = LightingQuality::high;
    effects.scenery = SceneryQuality::high;
    effects.fog = DistanceFog::on;
    effects.resolution = RenderResolution::r640x480;
    effects.interpolation = 0.375;
    checkpoint(*session.mission, render_session(session, effects), directory / "effects");
    std::ofstream audio(directory / "audio.pcm", std::ios::binary);
    for (auto sample : pcm) {
        audio.put(static_cast<char>(sample));
        audio.put(static_cast<char>(static_cast<std::uint16_t>(sample) >> 8));
    }
    require(static_cast<bool>(audio), "Cannot write resumed audio check");
}
void station_game(const std::filesystem::path& game, const std::filesystem::path& output) {
    require(std::filesystem::create_directory(output), "Station game output must be fresh");
    for (const auto* name : {"GLOBAL.BD", "SOUNDS.BD", "SWIV.CFG"}) {
        std::filesystem::copy_file(game / name, output / name);
    }
    std::optional<Archive> level;
    for (const auto& entry : std::filesystem::directory_iterator(game)) {
        if (entry.path().extension() != ".SLV") {
            continue;
        }
        try {
            level.emplace(scenario::station_start(Archive::open(entry.path())));
            break;
        } catch (const std::runtime_error&) {
        }
    }
    require(level.has_value(), "No station fixture is available");
    std::vector<std::uint8_t> bytes;
    for (const auto& member : level->resources()) {
        bytes.resize(std::max(bytes.size(), static_cast<std::size_t>(member.offset) + member.size));
        const auto data = level->load(member.id);
        std::copy(data.begin(), data.end(), bytes.begin() + member.offset);
    }
    const auto word = [&](std::uint32_t value) {
        for (unsigned byte = 0; byte < 4; ++byte) {
            bytes.push_back(static_cast<std::uint8_t>(value >> (byte * 8)));
        }
    };
    for (const auto& member : level->resources()) {
        word(member.offset);
        word(member.size);
        word(member.id);
    }
    word(static_cast<std::uint32_t>(level->resources().size() + 1));
    word(0);
    word(0);
    save_atomic_file(output / "TERRAN00.SLV", bytes);
}

void make_music(const std::filesystem::path& directory) {
    std::ofstream cue(directory / "music.cue");
    cue << "FILE \"music.bin\" BINARY\n";
    for (unsigned track = 1; track <= 9; ++track) {
        cue << " TRACK " << std::setw(2) << std::setfill('0') << track
            << " AUDIO\n INDEX 01 00:" << std::setw(2) << (track - 1) * 4 << ":00\n";
    }
    std::ofstream image(directory / "music.bin", std::ios::binary);
    for (unsigned index = 0; index < 9 * 300 * 2352 / 2; ++index) {
        const auto value = static_cast<std::uint16_t>(index * 73);
        image.put(static_cast<char>(value));
        image.put(static_cast<char>(value >> 8));
    }
}
void save_fixture(const std::filesystem::path& game, const std::filesystem::path& startup,
                  const std::filesystem::path& directory, int scenario) {
    require(std::filesystem::create_directory(directory), "Suspend fixture output must be fresh");
    auto session = start_mission(game, startup);
    if ((scenario >= 1 && scenario <= 3) || scenario == 7) {
        auto request = session.mission->request();
        request.cheat_mode = true;
        auto level = game / request.level_file;
        level.replace_extension(".SLV");
        session.mission = std::make_unique<Mission>(Archive::open(level), request,
                                                    session.frontend->configuration(), &session.globals);
        if (scenario <= 3) {
            session.mission->apply_cheat(200 + scenario);
        } else {
            for (int weapon = 0; weapon < 19; ++weapon) {
                session.mission->apply_cheat(weapon);
            }
            session.mission->apply_cheat(107);
            session.mission->apply_cheat(113);
        }
    }
    if (scenario == 5) {
        make_music(directory);
        session.cd_cue = directory / "music.cue";
        session.audio->open_music(session.cd_cue);
    }
    std::vector<std::int16_t> ignored;
    for (unsigned tick = 0; tick < (scenario == 7 ? 120u : 37u); ++tick) {
        step(session, ignored);
        if (scenario == 9 && session.mission->state().flight.control != PlayerControl::normal) {
            break;
        }
    }
    if (scenario == 9) {
        require(session.mission->state().flight.control != PlayerControl::normal,
                "Station fixture did not enter a vehicle changeover");
    }
    if (scenario == 6 || scenario == 7) {
        RenderTiming commands;
        commands.pass = RenderPass::preview;
        commands.output = RenderOutput::commands;
        render_session(session, commands);
    }
    if (scenario == 8) {
        frontend_key(session, 0x01);
        render_session(session);
    }
    if (scenario == 4) {
        frontend_key(session, pause_scan);
        render_session(session);
    }
    save_suspend(session, directory / "mission.os3");
    const auto original = read(directory / "mission.os3");
    session.asset_pack = AssetPack::trees();
    auto loaded = resume_session(session, directory / "mission.os3");
    require(loaded.asset_pack == session.asset_pack, "Menu resume dropped the selected asset pack");
    save_suspend(loaded, directory / "roundtrip.os3");
    require(read(directory / "roundtrip.os3") == original, "Suspend round trip changed retained state");
    auto broken = original;
    broken.back() ^= 1;
    save_atomic_file(directory / "bad.os3", broken);
    rejects([&] { load_suspend(game, directory / "bad.os3", {}, session.cd_cue); });
    broken.resize(broken.size() / 2);
    save_atomic_file(directory / "bad.os3", broken);
    rejects([&] { load_suspend(game, directory / "bad.os3", {}, session.cd_cue); });
    broken = original;
    broken[8] = 99;
    save_atomic_file(directory / "bad.os3", broken);
    rejects([&] { load_suspend(game, directory / "bad.os3", {}, session.cd_cue); });
    const auto wrong = directory / "wrong-game";
    std::filesystem::create_directory(wrong);
    auto globals = read(game / "GLOBAL.BD");
    globals.back() ^= 1;
    save_atomic_file(wrong / "GLOBAL.BD", globals);
    rejects([&] { load_suspend(wrong, directory / "mission.os3", {}, session.cd_cue); });
    require(read(directory / "mission.os3") == original, "Rejected load changed the valid suspend");
    outputs(session, directory / "reference");
    if (scenario == 0) {
        auto fresh = start_mission(game, startup);
        require(can_restart_mission(session), "Live mission cannot restart");
        RenderTiming preview;
        preview.pass = RenderPass::preview;
        const auto first = restart_mission(session, preview);
        const auto fresh_frame = render_session(fresh);
        const auto restarted = session.mission->state();
        const auto expected = fresh.mission->state();
        require(restarted.tick == expected.tick && restarted.weapons.progress == expected.weapons.progress &&
                    restarted.player == expected.player &&
                    std::equal(restarted.entities.begin(), restarted.entities.end(), expected.entities.begin(),
                               expected.entities.end(), [](const auto& a, const auto& b) {
                                   return a.slot == b.slot && a.words == b.words;
                               }) &&
                    !session.previous_state && session.previous_keys == KeyboardState{},
                "Restart changed mission entry state or retained old input");
        require(first.pixels == fresh_frame.pixels &&
                    render_session(session, preview).pixels == render_session(fresh, preview).pixels,
                "Restart did not initialize the camera and entry frame");
        require(read(directory / "mission.os3") == original, "Restart touched the suspend file");
    }
}
}

int main(int argc, char** argv) {
    try {
        basic();
        if (argc == 5 && std::string(argv[1]) == "--replay") {
            replay_test(argv[2], argv[3], argv[4]);
        } else if (argc == 4 && std::string(argv[1]) == "--station-game") {
            station_game(argv[2], argv[3]);
        } else if (argc == 6 && std::string(argv[1]) == "--save-fixture") {
            save_fixture(argv[2], argv[3], argv[4], std::stoi(argv[5]));
        } else if ((argc >= 5 && argc <= 7) && std::string(argv[1]) == "--resume-fixture") {
            auto session =
                load_suspend(argv[2], argv[3], {},
                             argc >= 6 && std::string(argv[5]) != "-" ? std::filesystem::path(argv[5])
                                                                      : std::filesystem::path{});
            outputs(session, argv[4]);
        } else {
            require(argc == 1, "Expected --save-fixture GAME STARTUP OUTPUT CASE or --resume-fixture GAME "
                               "FILE OUTPUT [CUE]");
        }
        std::cout << "Mission suspend checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
