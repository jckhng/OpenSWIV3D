#include "suspend.hpp"
#include "edition.hpp"
#include "pickup_types.hpp"
#include "state_types.hpp"
#include "atomic_file.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <set>

namespace swiv3d::detail {
namespace {
constexpr std::array<std::uint8_t, 8> suspend_magic{'O', 'S', 'W', 'I', 'V', 'S', 'U', 'S'};
constexpr std::uint32_t arcade_version = 5, turret_version = 6, orbit_version = 7;
constexpr std::uint32_t steering_version = 8, arcade_steering_version = 9;
constexpr std::uint32_t helicopter_version = 10, arcade_helicopter_version = 11;
constexpr std::uint32_t statistics_version = 12, arcade_statistics_version = 13;
constexpr std::uint64_t fingerprint_basis = UINT64_C(14695981039346656037);
constexpr std::uint64_t fingerprint_prime = UINT64_C(1099511628211);

std::uint64_t fingerprint(const std::uint8_t* bytes, std::size_t size, std::uint64_t hash) {
    for (std::size_t index = 0; index < size; ++index) {
        hash = (hash ^ bytes[index]) * fingerprint_prime;
    }
    return hash;
}
struct Dependency {
    std::string name;
    std::uint64_t size = 0, hash = 0;
    void checkpoint(StateArchive& archive) {
        archive(name, size, hash);
    }
};
Dependency dependency(const std::filesystem::path& path, const DiscFingerprint* disc) {
    return {path.filename().u8string(), std::filesystem::file_size(path), disc ? disc->hash(path) : file_fingerprint(path)};
}
void verify(const Dependency& expected, const std::filesystem::path& path, const DiscFingerprint* disc = nullptr) {
    StateArchive::require(std::filesystem::is_regular_file(path) &&
                              std::filesystem::file_size(path) == expected.size &&
                              (disc ? disc->hash(path) : file_fingerprint(path)) == expected.hash,
                          "Suspend resource identity differs from the installed game");
}
std::filesystem::path level_path(const std::filesystem::path& game, const std::string& name) {
    const std::filesystem::path relative = std::filesystem::u8path(name);
    StateArchive::require(!name.empty() && relative == relative.filename() && !relative.has_root_path(),
                          "Invalid suspended level filename");
    auto path = game / relative;
    path.replace_extension(".SLV");
    return path;
}
}

std::uint64_t state_fingerprint(const std::vector<std::uint8_t>& bytes) {
    return fingerprint(bytes.data(), bytes.size(), fingerprint_basis);
}
std::uint64_t file_fingerprint(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        throw std::runtime_error("Cannot read suspend dependency");
    }
    std::array<std::uint8_t, 65536> buffer{};
    auto hash = fingerprint_basis;
    while (input) {
        input.read(reinterpret_cast<char*>(buffer.data()), buffer.size());
        hash = fingerprint(buffer.data(), static_cast<std::size_t>(input.gcount()), hash);
    }
    StateArchive::require(input.eof(), "Cannot finish reading suspend dependency");
    return hash;
}

DiscFingerprint::DiscFingerprint(const std::filesystem::path& image)
    : path_(std::filesystem::canonical(image)), size_(std::filesystem::file_size(path_)),
      modified_(std::filesystem::last_write_time(path_)),
      hash_(std::async(std::launch::async, file_fingerprint, path_)) {}

bool DiscFingerprint::ready() const {
    return hash_.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}

std::uint64_t DiscFingerprint::hash(const std::filesystem::path& image) const {
    const auto result = hash_.get();
    if (std::filesystem::canonical(image) != path_ || std::filesystem::file_size(image) != size_ ||
        std::filesystem::last_write_time(image) != modified_) {
        return file_fingerprint(image);
    }
    return result;
}

void checkpoint_delta(StateArchive& archive, std::vector<std::uint8_t>& bytes,
                      const std::vector<std::uint8_t>& original) {
    auto identity = state_fingerprint(original);
    const auto expected = identity;
    archive(identity);
    StateArchive::require(identity == expected,
                          "Suspended mission initialization differs from the installed resources");
    struct Change {
        std::uint64_t offset = 0;
        std::uint8_t value = 0;
        void checkpoint(StateArchive& archive) {
            archive(offset, value);
        }
    };
    std::vector<Change> changes;
    if (!archive.loading()) {
        StateArchive::require(bytes.size() == original.size(), "Mutable mission storage changed size");
        for (std::size_t index = 0; index < bytes.size(); ++index) {
            if (bytes[index] != original[index]) {
                changes.push_back({index, bytes[index]});
            }
        }
    }
    archive(changes);
    if (!archive.loading()) {
        return;
    }
    bytes = original;
    std::optional<std::uint64_t> previous;
    for (const auto& change : changes) {
        StateArchive::require(change.offset < bytes.size() && (!previous || change.offset > *previous),
                              "Invalid suspended resource mutation");
        bytes[static_cast<std::size_t>(change.offset)] = change.value;
        previous = change.offset;
    }
}

void validate_suspended_mission(const MissionState& state) {
    StateArchive::require(
        !state.entities.empty() && state.entities.size() <= object_slots + 1 && state.messages.size() <= 50 &&
            static_cast<unsigned>(state.flight.craft) <= static_cast<unsigned>(CraftKind::skimmer),
        "Invalid suspended mission state");
    std::array<const EntityState*, object_slots + 1> actors{};
    for (const auto& actor : state.entities) {
        StateArchive::require(actor.slot >= 0 && actor.slot <= static_cast<int>(object_slots) &&
                                  !actors[actor.slot],
                              "Invalid suspended actor slot");
        StateArchive::require(actor.words[26] >= 0 &&
                                  actor.words[26] <= static_cast<int>(Behavior::intro_rocket) &&
                                  (state.rules == RuleSet::arcade || actor.words[26] != static_cast<int>(Behavior::arcade_repair)),
                              "Invalid suspended actor behavior");
        actors[actor.slot] = &actor;
    }
    StateArchive::require(state.player >= 0 && state.player <= static_cast<int>(object_slots) &&
                              actors[state.player],
                          "Missing suspended player");
    std::array<bool, object_slots + 1> linked{};
    for (int slot : state.grid) {
        while (slot != no_entity) {
            StateArchive::require(slot >= 0 && slot <= static_cast<int>(object_slots) && actors[slot] &&
                                      !linked[slot],
                                  "Invalid suspended object grid");
            linked[slot] = true;
            slot = actors[slot]->words[0];
        }
    }
    for (auto binding : state.flight.bindings) {
        StateArchive::require(binding < KeyboardState{}.size(), "Invalid suspended control binding");
    }
    for (const auto& target : state.objective_targets) {
        StateArchive::require(target.entity >= 0 && target.entity <= static_cast<int>(object_slots) &&
                                  actors[target.entity],
                              "Invalid suspended objective");
    }
    std::array<bool, ground_effect_slots> effects{};
    for (int first : {state.ground_effects.active, state.ground_effects.free}) {
        for (int slot = first; slot != no_entity; slot = state.ground_effects.records[slot].next) {
            StateArchive::require(slot >= 0 && slot < static_cast<int>(ground_effect_slots) && !effects[slot],
                                  "Invalid suspended ground effect chain");
            effects[slot] = true;
        }
    }
}

void ArcadeCheckpoint::observe(MissionSession& session, const std::filesystem::path& path,
                               const std::filesystem::path& settings) {
    if (session.rules != RuleSet::arcade) { return; }
    const auto phase = session.frontend->state().phase;
    if (session.mission.get() != owner_ || (phase != FrontendPhase::mission_request &&
        phase != FrontendPhase::mission_results && !session.frontend->state().mission_menu)) {
        *this = {};
    }
    if (!session.mission || defeated_) { return; }
    if (phase == FrontendPhase::mission_request && !owner_) {
        std::vector<std::uint8_t> entry;
        StateArchive archive(entry, StateMode::save);
        session.frontend->checkpoint(archive);
        entry_ = std::move(entry);
        owner_ = session.mission.get();
    }
    if (!owner_) { return; }
    if (phase == FrontendPhase::mission_results) {
        if (session.mission->state().finish != FinishKind::death) {
            *this = {};
            return;
        }
        defeated_ = true;
        if (!snapshot_.empty()) {
            retry_ = encode_suspend(session, snapshot_, path, {settings});
            snapshot_.clear();
            save_atomic_file(path, retry_);
        }
        return;
    }
    if (phase != FrontendPhase::mission_request || !can_suspend(session) || ++frames_ < mission_tick_rate) {
        return;
    }
    frames_ = 0;
    const auto state = session.mission->state();
    constexpr unsigned first = 10 * mission_tick_rate, interval = 30 * mission_tick_rate;
    const unsigned due = last_tick_ == 0 ? first : last_tick_ + interval;
    if (state.tick < due || state.finish != FinishKind::none ||
        state.flight.control != PlayerControl::normal || state.extracting) { return; }
    const auto player = std::find_if(state.entities.begin(), state.entities.end(),
                                    [&](const auto& actor) { return actor.slot == state.player; });
    if (player == state.entities.end() || player->words[2] < normal_health / 2) { return; }
    snapshot_ = capture_session(session);
    last_tick_ = state.tick;
}

MissionSession ArcadeCheckpoint::retry(const MissionSession& current) const {
    StateArchive::require(defeated_ && has_retry() && owner_ == current.mission.get(), "No checkpoint for this attempt");
    // Never substitute another pilot's on-disk checkpoint after an early death.
    auto restored = restore_session(current.game, retry_, current.profile, current.cd_cue, current.disc);
    restored.asset_pack = current.asset_pack;
    return restored;
}

void ArcadeCheckpoint::resumed(const MissionSession& session) {
    // A second quick defeat should still offer the last safe point.
    owner_ = session.mission.get();
    defeated_ = false;
    frames_ = 0;
}

bool can_suspend(const MissionSession& session) {
    if (!session.frontend || !session.mission || session.cutscene || session.movie_preparation_work != 0 ||
        session.movie_video_work != 0) {
        return false;
    }
    const auto frontend = session.frontend->state();
    return frontend.phase == FrontendPhase::mission_request || frontend.mission_menu;
}

void save_suspend(MissionSession& session, const std::filesystem::path& path,
                  const std::vector<std::filesystem::path>& protected_files) {
    save_atomic_file(path, encode_suspend(session, capture_session(session), path, protected_files));
}

std::vector<std::uint8_t> capture_session(MissionSession& session) {
    StateArchive::require(can_suspend(session), "Enter a mission before recording");
    auto configuration = session.frontend->configuration();
    auto saved_request = session.mission->request();
    std::vector<std::uint8_t> payload;
    StateArchive archive(payload, StateMode::save);
    archive(configuration, saved_request, session.previous_keys, session.cd_timer, session.movies,
            session.frontend_playback, session.opening_movie, session.menu_updates, session.render_rate,
            session.movie_timing, session.clock, session.previous_state);
    session.frontend->checkpoint(archive);
    session.mission->checkpoint(archive, session.globals);
    session.audio->checkpoint(archive);
    session.mission->effects_checkpoint(archive);
    session.mission->lighting_checkpoint(archive);
    session.mission->destruction_checkpoint(archive);
    return payload;
}

std::vector<std::uint8_t> encode_suspend(MissionSession& session, const std::vector<std::uint8_t>& snapshot,
                                         const std::filesystem::path& path,
                                         const std::vector<std::filesystem::path>& protected_files) {
    // A replay can wrap an earlier playable snapshot on the first results frame.
    const bool results = session.mission && session.frontend &&
                         session.frontend->state().phase == FrontendPhase::mission_results;
    StateArchive::require(can_suspend(session) || results, "Enter a mission before suspending");
    const auto request = session.mission->request();
    std::vector<std::filesystem::path> sources{session.game / "GLOBAL.BD", session.game / "SOUNDS.BD",
                                               level_path(session.game, request.level_file)};
    const auto music = session.audio->dependencies();
    sources.insert(sources.end(), music.begin(), music.end());
    auto protected_paths = sources;
    protected_paths.insert(protected_paths.end(), protected_files.begin(), protected_files.end());
    protected_paths.push_back(session.game / "SWIV.CFG");
    if (!session.profile.empty()) {
        protected_paths.push_back(session.profile);
    }
    validate_atomic_destination(path, protected_paths);
    std::vector<Dependency> resources;
    for (const auto& source : sources) {
        const auto* disc = !music.empty() && source == music.back() ? session.disc.get() : nullptr;
        resources.push_back(dependency(source, disc));
    }
    std::vector<std::uint8_t> payload;
    StateArchive archive(payload, StateMode::save);
    archive(resources);
    payload.insert(payload.end(), snapshot.begin(), snapshot.end());
    auto magic = suspend_magic;
    auto version = session.rules == RuleSet::arcade ? arcade_statistics_version : statistics_version;
    auto hash = state_fingerprint(payload);
    std::vector<std::uint8_t> file;
    StateArchive header(file, StateMode::save);
    header(magic, version, hash, payload);
    return file;
}

MissionSession resume_session(const MissionSession& current, const std::filesystem::path& path) {
    auto restored = load_suspend(current.game, path, current.profile, current.cd_cue, current.disc);
    StateArchive::require(restored.rules == current.rules, "Save uses different gameplay rules");
    // A pack belongs to the current host, independent of the saved game.
    restored.asset_pack = current.asset_pack;
    return restored;
}

MissionSession load_suspend(const std::filesystem::path& game, const std::filesystem::path& path,
                            const std::filesystem::path& profile, const std::filesystem::path& cd_cue,
                            std::shared_ptr<const DiscFingerprint> disc) {
    StateArchive::require(std::filesystem::file_size(path) <= maximum_suspend_bytes,
                          "Suspend file exceeds its size limit");
    std::ifstream input(path, std::ios::binary);
    StateArchive::require(static_cast<bool>(input), "Cannot read suspended mission");
    std::vector<std::uint8_t> file{std::istreambuf_iterator<char>(input), {}};
    StateArchive::require(!input.bad(), "Cannot finish reading suspended mission");
    return restore_session(game, std::move(file), profile, cd_cue, std::move(disc));
}

MissionSession restore_session(const std::filesystem::path& folder, std::vector<std::uint8_t> file,
                               const std::filesystem::path& profile, const std::filesystem::path& cd_cue,
                               std::shared_ptr<const DiscFingerprint> disc) {
    std::array<std::uint8_t, 8> magic{};
    std::uint32_t version = 0;
    std::uint64_t hash = 0;
    std::vector<std::uint8_t> payload;
    StateArchive header(file, StateMode::load);
    header(magic, version, hash, payload);
    header.finish();
    StateArchive::require(magic == suspend_magic && version >= 1 && version <= arcade_statistics_version,
                          "Unsupported mission suspend format");
    StateArchive::require(hash == state_fingerprint(payload), "Mission suspend checksum differs");
    StateArchive archive(payload, StateMode::load);
    std::vector<Dependency> resources;
    std::vector<std::uint8_t> configuration;
    FrontendState request;
    archive(resources, configuration, request);
    StateArchive::require(resources.size() == 3 || resources.size() == 5,
                          "Invalid suspended dependency list");
    const auto game = game_data_directory(folder);
    const auto level = level_path(game, request.level_file);
    verify(resources[0], game / "GLOBAL.BD");
    verify(resources[1], game / "SOUNDS.BD");
    verify(resources[2], level);
    if (!profile.empty()) {
        validate_atomic_destination(profile, {game / "SWIV.CFG"});
    }
    MissionSession session{Archive::open(game / "GLOBAL.BD")};
    const bool arcade = (version >= arcade_version && version <= orbit_version) ||
                        version == arcade_steering_version || version == arcade_helicopter_version ||
                        version == arcade_statistics_version;
    session.rules = arcade ? RuleSet::arcade : RuleSet::original;
    session.game = game;
    session.profile = profile;
    session.frontend = std::make_unique<Frontend>(session.globals, configuration);
    session.audio = std::make_unique<Audio>(Archive::open(game / "SOUNDS.BD"));
    if (resources.size() == 5) {
        const auto cue_name = std::filesystem::u8path(resources[3].name);
        StateArchive::require(!cue_name.empty() && cue_name == cue_name.filename() &&
                                  !cue_name.has_root_path(),
                              "Invalid suspended CD cue name");
        session.cd_cue = cd_cue.empty() ? folder / cue_name : cd_cue;
        StateArchive::require(std::filesystem::is_regular_file(session.cd_cue),
                              "This suspend requires --cd-cue FILE");
        session.audio->open_music(session.cd_cue);
        const auto music = session.audio->dependencies();
        verify(resources[3], music.at(0));
        verify(resources[4], music.at(1), disc.get());
        session.disc = std::move(disc);
    }
    archive(session.previous_keys, session.cd_timer, session.movies, session.frontend_playback,
            session.opening_movie, session.menu_updates, session.render_rate, session.movie_timing,
            session.clock, session.previous_state);
    session.frontend->checkpoint(archive);
    session.mission =
        std::make_unique<Mission>(Archive::open(level), request, configuration, &session.globals, session.rules);
    const auto format = version >= statistics_version ? ArcadeFormat::statistics :
                        version >= helicopter_version ? ArcadeFormat::helicopter :
                        version >= steering_version ? ArcadeFormat::steering :
                        version >= orbit_version ? ArcadeFormat::orbit :
                        version >= turret_version ? ArcadeFormat::turret : ArcadeFormat::streak;
    session.mission->checkpoint(archive, session.globals, format);
    session.audio->checkpoint(archive);
    if (version >= 2) {
        session.mission->effects_checkpoint(archive);
    }
    if (version >= 3) {
        session.mission->lighting_checkpoint(archive);
    }
    if (version >= 4) {
        session.mission->destruction_checkpoint(archive);
    }
    archive.finish();
    StateArchive::require(can_suspend(session), "Suspend file has no retained mission");
    session.resumed = true;
    return session;
}
}
