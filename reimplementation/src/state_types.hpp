#pragma once

#include "state_archive.hpp"
#include "audio.hpp"
#include "mission_render.hpp"

namespace swiv3d::detail {
inline void checkpoint_fields(StateArchive& archive, LandscapeClock& value) {
    archive(value.rotor, value.water);
}
inline void checkpoint_fields(StateArchive& archive, MenuRow& value) {
    archive(value.text, value.value, value.colour, value.kind, value.option, value.selection_bottom_border);
}
inline void checkpoint_fields(StateArchive& archive, MissionResult& value) {
    archive(value.outcome, value.profile, value.elapsed_updates, value.landscape_clock,
            value.objective_heading, value.control_ticks, value.effects_phase, value.engine_pitch,
            value.weapon_progress, value.direction_steps, value.flight_attitude, value.node_range,
            value.level_score, value.ratios, value.game_counter);
}
inline void checkpoint_fields(StateArchive& archive, FrontendState& value) {
    archive(value.phase, value.selection, value.width, value.player, value.language, value.music_type,
            value.level, value.water, value.craft, value.landscape_clock, value.objective_heading,
            value.control_ticks, value.effects_phase, value.engine_pitch, value.weapon_progress,
            value.direction_steps, value.flight_attitude, value.node_range, value.sequence_offset,
            value.movie, value.level_file, value.tracks, value.mission_profile, value.gamma, value.volumes,
            value.screen_size, value.detail, value.debug_controls, value.cheats_unlocked, value.cheat_mode,
            value.mission_menu, value.debug_counter, value.credit_page, value.game_counter,
            value.grab_statistics, value.grab_name);
}
inline void checkpoint_fields(StateArchive& archive, EntityState& value) {
    archive(value.slot, value.words);
}
inline void checkpoint_fields(StateArchive& archive, ObjectiveState& value) {
    archive(value.entity, value.priority);
}
inline void checkpoint_fields(StateArchive& archive, SoundEvent& value) {
    archive(value.tick, value.actor, value.sound, value.action);
}
inline void checkpoint_fields(StateArchive& archive, FlightState& value) {
    archive(value.craft, value.control, value.weapon_hold, value.power, value.steering_force,
            value.wheel_direction, value.wheel_target, value.attitude, value.bindings, value.controller,
            value.axis_bindings, value.axes, value.control_ticks, value.previous_heading, value.engine_pitch,
            value.maximum_height, value.ground_impacts);
}
inline void checkpoint_fields(StateArchive& archive, WeaponState& value) {
    archive(value.primary_level, value.primary_held, value.ammunition, value.selected, value.requested,
            value.phase, value.progress, value.shield, value.mounts, value.buddies, value.collected,
            value.secrets);
}
inline void checkpoint_fields(StateArchive& archive, GameMessage& value) {
    archive(value.group, value.id, value.colour, value.position, value.velocity, value.angles, value.spin,
            value.lifetime, value.screen_y);
}
inline void checkpoint_fields(StateArchive& archive, GroundEffect& value) {
    archive(value.position, value.lifetime, value.kind, value.next);
}
inline void checkpoint_fields(StateArchive& archive, GroundEffects& value) {
    archive(value.records, value.active, value.free);
}
inline void checkpoint_fields(StateArchive& archive, BuggySteering& steering) {
    archive(steering.heading, steering.stick, steering.aligning);
    StateArchive::require(steering.heading >= (steering.aligning ? 0 : -1) && steering.heading < 512 &&
                          steering.stick >= -256 && steering.stick <= 256, "Invalid buggy steering");
}
inline void checkpoint_fields(StateArchive& archive, CameraOrbit& view) {
    archive(view.yaw, view.pitch, view.wait, view.progress);
    StateArchive::require(view.yaw >= -CameraOrbit::turn / 2 && view.yaw < CameraOrbit::turn / 2 &&
                          view.pitch >= CameraOrbit::min_pitch && view.pitch <= CameraOrbit::max_pitch &&
                          view.wait >= 0 && view.wait <= CameraOrbit::delay &&
                          view.progress >= 0 && view.progress < CameraOrbit::complete, "Invalid camera orbit");
}
inline void checkpoint_fields(StateArchive& archive, MissionState& value) {
    archive(value.camera_jump, value.boss_destroyed, value.boss_volley, value.node_range,
            value.object_direction, value.craft_set, value.water_flags, value.free_slot, value.player,
            value.objectives, value.pickups, value.secrets, value.phase, value.finish, value.finish_counter,
            value.objectives_completed, value.objective_state, value.last_objective, value.extracting,
            value.line_colour, value.tick, value.landscape_clock, value.flight, value.weapons,
            value.objective_heading, value.score, value.display_score, value.health_bar, value.game_counter,
            value.shots, value.kills, value.effects_phase, value.direction_steps, value.gun_pitch,
            value.unassigned_air_returns, value.entities, value.objective_targets, value.sound_events,
            value.messages, value.ground_effects, value.grid, value.lighting, value.models, value.textures,
            value.filters);
}
inline void checkpoint_fields(StateArchive& archive, Camera& value) {
    archive(value.followed, value.target, value.position, value.tilt, value.yaw, value.pitch,
            value.hold_position, value.lock, value.objective, value.terrain_slopes, value.water_clock);
}
inline void checkpoint_fields(StateArchive& archive, SoundVoice& value) {
    archive(value.sound, value.actor, value.flags, value.volume, value.pan, value.rate, value.position);
}
inline void checkpoint_fields(StateArchive& archive, SoundListener& value) {
    archive(value.position, value.right, value.forward);
}
inline void checkpoint_fields(StateArchive& archive, PcmSample& value) {
    archive(value.rate, value.channels, value.samples, value.bits);
}
inline void checkpoint_fields(StateArchive& archive, MovieSound::State& value) {
    archive(value.available, value.queued, value.completed, value.decoded, value.epoch, value.lengths,
            value.positions, value.current, value.last_ready, value.playing, value.ended);
}
inline void checkpoint_fields(StateArchive& archive, Audio::OpeningClock& value) {
    archive(value.wait_return, value.first_timestamp, value.driver_entry, value.activation);
}
}
