#pragma once
// AUTO-GENERATED from src/script/api_manifest.json. Do not edit manually.
#include <array>
#include <cstdint>
#include <string_view>

namespace waterengine::script::api {
inline constexpr uint32_t kManifestVersion = 1u;
inline constexpr std::string_view kManifestSha256 = "bdde1d4388d3dde536fdbfa51dff9697ee717f803b6c79529799929889b1daec";
inline constexpr std::string_view kPinnedLuaVersion = "5.4.9";
inline constexpr std::array<std::string_view, 8> kSimSummaryFields = {"rules_version", "tick", "p1_hp", "p1_max_hp", "p2_hp", "p2_max_hp", "p1_mana", "health"};
inline constexpr std::array<std::string_view, 72> kEngineFunctions = {"emit_hint", "get_entity_health", "set_hud_state", "set_frame_rate_overlay", "set_camera_look_scale", "set_audio_mix", "play_audio_cue", "set_camera_cue", "set_camera_overlay", "set_screen_fx", "set_audio_filter", "spawn_vfx", "load_level", "play_anim", "read_json", "save_kv", "read_json_table", "set_menu_state", "material_fabric_version", "scene_models_version", "flow_ribbons_version", "preview_stream_version", "preview_pointer_version", "view_projection_version", "world_to_view", "screen_ray", "view_to_plane", "ui_layout_version", "ui_primitives_version", "screenshot_export_version", "request_screenshot", "set_audio_layers", "music_beat_version", "music_beat_configure", "music_beat_define_state", "music_beat_set_state", "music_beat_stinger", "text_texture_version", "text_font_version", "load_text_font", "text_card_version", "create_text_texture", "update_text_texture", "release_text_texture", "text_texture_info", "walker_version", "walker_create", "walker_destroy", "walker_add_box", "walker_add_ramp", "walker_add_heightfield", "walker_add_mesh", "walker_add_dynamic_box", "walker_update_dynamic_box", "walker_remove_dynamic_box", "walker_set_input", "walker_step", "walker_state", "level_objects_version", "level_objects_load", "level_objects_info", "level_objects_set_transform", "level_objects_set_collider_enabled", "level_objects_query_sphere", "level_objects_cast_segment", "set_ui_frame", "start_match", "start_direct_match", "restart_match", "return_to_menu", "pause_match", "load_kv"};
} // namespace waterengine::script::api

#define WATERENGINE_LUA_BINDINGS(X) \
    X(emit_hint) \
    X(get_entity_health) \
    X(set_hud_state) \
    X(set_frame_rate_overlay) \
    X(set_camera_look_scale) \
    X(set_audio_mix) \
    X(play_audio_cue) \
    X(set_camera_cue) \
    X(set_camera_overlay) \
    X(set_screen_fx) \
    X(set_audio_filter) \
    X(spawn_vfx) \
    X(load_level) \
    X(play_anim) \
    X(read_json) \
    X(save_kv) \
    X(read_json_table) \
    X(set_menu_state) \
    X(material_fabric_version) \
    X(scene_models_version) \
    X(flow_ribbons_version) \
    X(preview_stream_version) \
    X(preview_pointer_version) \
    X(view_projection_version) \
    X(world_to_view) \
    X(screen_ray) \
    X(view_to_plane) \
    X(ui_layout_version) \
    X(ui_primitives_version) \
    X(screenshot_export_version) \
    X(request_screenshot) \
    X(set_audio_layers) \
    X(music_beat_version) \
    X(music_beat_configure) \
    X(music_beat_define_state) \
    X(music_beat_set_state) \
    X(music_beat_stinger) \
    X(text_texture_version) \
    X(text_font_version) \
    X(load_text_font) \
    X(text_card_version) \
    X(create_text_texture) \
    X(update_text_texture) \
    X(release_text_texture) \
    X(text_texture_info) \
    X(walker_version) \
    X(walker_create) \
    X(walker_destroy) \
    X(walker_add_box) \
    X(walker_add_ramp) \
    X(walker_add_heightfield) \
    X(walker_add_mesh) \
    X(walker_add_dynamic_box) \
    X(walker_update_dynamic_box) \
    X(walker_remove_dynamic_box) \
    X(walker_set_input) \
    X(walker_step) \
    X(walker_state) \
    X(level_objects_version) \
    X(level_objects_load) \
    X(level_objects_info) \
    X(level_objects_set_transform) \
    X(level_objects_set_collider_enabled) \
    X(level_objects_query_sphere) \
    X(level_objects_cast_segment) \
    X(set_ui_frame) \
    X(start_match) \
    X(start_direct_match) \
    X(restart_match) \
    X(return_to_menu) \
    X(pause_match) \
    X(load_kv)
