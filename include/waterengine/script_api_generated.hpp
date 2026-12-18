#pragma once
// AUTO-GENERATED from src/script/api_manifest.json. Do not edit manually.
#include <array>
#include <cstdint>
#include <string_view>

namespace waterengine::script::api {
inline constexpr uint32_t kManifestVersion = 1u;
inline constexpr std::string_view kManifestSha256 = "35dbc18be7b7867189ef269feba30d885e53e2e521c9b65e41f84ca4df4d3da3";
inline constexpr std::string_view kPinnedLuaVersion = "5.4.9";
inline constexpr std::array<std::string_view, 8> kSimSummaryFields = {"rules_version", "tick", "p1_hp", "p1_max_hp", "p2_hp", "p2_max_hp", "p1_mana", "health"};
inline constexpr std::array<std::string_view, 29> kEngineFunctions = {"emit_hint", "get_entity_health", "set_hud_state", "set_camera_look_scale", "set_audio_mix", "play_audio_cue", "set_camera_cue", "set_camera_overlay", "set_screen_fx", "set_audio_filter", "spawn_vfx", "load_level", "play_anim", "read_json", "save_kv", "read_json_table", "set_menu_state", "material_fabric_version", "scene_models_version", "preview_stream_version", "preview_pointer_version", "ui_layout_version", "set_ui_frame", "start_match", "start_direct_match", "restart_match", "return_to_menu", "pause_match", "load_kv"};
} // namespace waterengine::script::api

#define WATERENGINE_LUA_BINDINGS(X) \
    X(emit_hint) \
    X(get_entity_health) \
    X(set_hud_state) \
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
    X(preview_stream_version) \
    X(preview_pointer_version) \
    X(ui_layout_version) \
    X(set_ui_frame) \
    X(start_match) \
    X(start_direct_match) \
    X(restart_match) \
    X(return_to_menu) \
    X(pause_match) \
    X(load_kv)
