cmake_minimum_required(VERSION 3.20)
project(WaterEngine VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(WATERENGINE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}")

add_library(waterengine_core STATIC
    src/animation/local_sampler.cpp
    src/animation/skeleton.cpp
    src/animation/contact_pose.cpp
    src/animation/pose_blend.cpp
    src/animation/skinning.cpp
    src/animation/glb_clip.cpp
    src/animation/anim_player.cpp
    src/animation/spring_bone.cpp
    src/geometry/overlap.cpp
    src/geometry/segment.cpp
    src/geometry/segment_cast.cpp
    src/geometry/capsule.cpp
    src/geometry/hit_volume.cpp
    src/core/version.cpp
    src/core/move.cpp
    src/core/replay.cpp
    src/core/guide_config.cpp
    src/core/strict_json.cpp
    src/core/atomic_save.cpp
    src/core/level_manifest.cpp
    src/core/camera_controller.cpp
    src/core/camera_projection.cpp
    src/core/walker.cpp
    src/core/audio_cue.cpp
    src/vfx/vfx_runtime.cpp
    src/vfx/debris_emission.cpp
)
target_compile_features(waterengine_core PUBLIC cxx_std_20)
target_include_directories(waterengine_core PUBLIC "${WATERENGINE_ROOT}/include")
target_compile_definitions(waterengine_core PRIVATE WATERENGINE_VERSION="${PROJECT_VERSION}")

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    if(WIN32)
        add_executable(waterengine src/windows/main.cpp)
        target_link_libraries(waterengine PRIVATE waterengine_core)
    elseif(ANDROID)
        add_library(waterengine SHARED src/android/entry.cpp)
        target_link_libraries(waterengine PRIVATE waterengine_core)
        file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/version.txt" CONTENT "${PROJECT_VERSION}")
    endif()
endif()

include(CTest)

option(WATERENGINE_SCRIPT "Build the standalone Lua 5.4 script host" OFF)
if(WATERENGINE_SCRIPT)
    add_subdirectory(src/script)

    # Register a build-time Lua syntax gate using luac -p (incremental per .lua file).
    # Any syntax error fails the CMake build, matching compiled-language workflows.
    function(waterengine_add_lua_check TARGET_NAME SCRIPTS_DIR)
        file(GLOB_RECURSE _lua_scripts CONFIGURE_DEPENDS "${SCRIPTS_DIR}/*.lua")
        set(_stamp_outputs)
        foreach(_script IN LISTS _lua_scripts)
            file(RELATIVE_PATH _rel "${SCRIPTS_DIR}" "${_script}")
            set(_stamp "${CMAKE_CURRENT_BINARY_DIR}/lua_check/${TARGET_NAME}/${_rel}.ok")
            get_filename_component(_stamp_dir "${_stamp}" DIRECTORY)
            add_custom_command(
                OUTPUT "${_stamp}"
                DEPENDS "${_script}" luac
                COMMAND "${CMAKE_COMMAND}" -E make_directory "${_stamp_dir}"
                COMMAND $<TARGET_FILE:luac> -p "${_script}"
                COMMAND "${CMAKE_COMMAND}" -E touch "${_stamp}"
                COMMENT "Validating Lua syntax: ${_rel}"
                VERBATIM
            )
            list(APPEND _stamp_outputs "${_stamp}")
        endforeach()
        add_custom_target(${TARGET_NAME} ALL DEPENDS ${_stamp_outputs})
    endfunction()

    if(BUILD_TESTING AND CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
        waterengine_add_lua_check(waterengine_lua_validate "${CMAKE_CURRENT_SOURCE_DIR}/tests/lua_samples")
    endif()
endif()

option(WATERENGINE_DESKTOP "Build the Windows SDL3 / Filament sample" OFF)
if(WIN32 AND WATERENGINE_DESKTOP)
    add_subdirectory(src/desktop)
endif()

if(BUILD_TESTING AND CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)

    add_executable(local_light_budget_test tests/local_light_budget_test.cpp)
    target_link_libraries(local_light_budget_test PRIVATE waterengine_core)
    add_test(NAME core.local_light_budget COMMAND local_light_budget_test)
    add_executable(probe_mix_test tests/probe_mix_test.cpp)
    target_compile_features(probe_mix_test PRIVATE cxx_std_20)
    target_include_directories(probe_mix_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/script")
    add_test(NAME core.probe_mix COMMAND probe_mix_test)

    add_executable(debris_emission_test tests/debris_emission_test.cpp)
    target_link_libraries(debris_emission_test PRIVATE waterengine_core)
    add_test(NAME core.debris_emission COMMAND debris_emission_test)

    add_executable(footstep_track_test tests/footstep_track_test.cpp)
    target_link_libraries(footstep_track_test PRIVATE waterengine_core)
    add_test(NAME core.footstep_track COMMAND footstep_track_test)

    add_executable(effect_track_test tests/effect_track_test.cpp)
    target_include_directories(effect_track_test PRIVATE include)
    add_test(NAME presentation.effect_track COMMAND effect_track_test)
    add_executable(projectile_surface_test tests/projectile_surface_test.cpp)
    target_include_directories(projectile_surface_test PRIVATE include)
    add_test(NAME presentation.projectile_surface COMMAND projectile_surface_test)
    add_executable(runner_frame_intervals_test tests/frame_intervals_test.cpp)
    target_compile_features(runner_frame_intervals_test PRIVATE cxx_std_20)
    add_test(NAME runner.frame_intervals COMMAND runner_frame_intervals_test)
    add_subdirectory(tests/animation)
    add_subdirectory(tests/geometry)
    add_executable(waterengine_core_tests tests/core_version_test.cpp)
    target_link_libraries(waterengine_core_tests PRIVATE waterengine_core)
    add_test(NAME core.version COMMAND waterengine_core_tests ${PROJECT_VERSION})

    add_executable(waterengine_input_frame_tests tests/input_frame_test.cpp)
    target_link_libraries(waterengine_input_frame_tests PRIVATE waterengine_core)
    add_test(NAME input.frame COMMAND waterengine_input_frame_tests)

    add_executable(input_kit_test tests/input_kit_test.cpp)
    target_link_libraries(input_kit_test PRIVATE waterengine_core)
    add_test(NAME input.kit COMMAND input_kit_test)

    add_executable(ui_canvas_test tests/ui_canvas_test.cpp)
    target_link_libraries(ui_canvas_test PRIVATE waterengine_core)
    add_test(NAME ui.canvas COMMAND ui_canvas_test)

    add_executable(level_manifest_test tests/level_manifest_test.cpp)
    target_link_libraries(level_manifest_test PRIVATE waterengine_core)
    add_test(NAME level.manifest COMMAND level_manifest_test)

    add_executable(atomic_save_test tests/atomic_save_test.cpp)
    target_link_libraries(atomic_save_test PRIVATE waterengine_core)
    add_test(NAME config.atomic_save COMMAND atomic_save_test)

    add_executable(waterengine_move_tests tests/move_test.cpp)
    target_link_libraries(waterengine_move_tests PRIVATE waterengine_core)
    add_test(NAME move.600 COMMAND waterengine_move_tests 600)
    add_test(NAME move.10000 COMMAND waterengine_move_tests 10000)
    set_tests_properties(move.10000 PROPERTIES DEPENDS move.600)

    add_executable(camera_controller_test tests/camera_controller_test.cpp)
    target_link_libraries(camera_controller_test PRIVATE waterengine_core)
    add_test(NAME input.camera COMMAND camera_controller_test)

    add_executable(camera_projection_test tests/camera_projection_test.cpp)
    target_link_libraries(camera_projection_test PRIVATE waterengine_core)
    add_test(NAME camera.projection COMMAND camera_projection_test)

    add_executable(walker_test tests/walker_test.cpp)
    target_link_libraries(walker_test PRIVATE waterengine_core)
    add_test(NAME walker.core COMMAND walker_test)

    add_executable(audio_cue_test tests/audio_cue_test.cpp)
    target_link_libraries(audio_cue_test PRIVATE waterengine_core)
    add_test(NAME audio.cue COMMAND audio_cue_test)

    add_executable(music_director_test tests/music_director_test.cpp)
    target_link_libraries(music_director_test PRIVATE waterengine_core)
    add_test(NAME audio.music_director COMMAND music_director_test)

    add_executable(presentation_event_gate_test tests/presentation_event_gate_test.cpp)
    target_link_libraries(presentation_event_gate_test PRIVATE waterengine_core)
    add_test(NAME presentation.confirmed_cues COMMAND presentation_event_gate_test)
    add_executable(effect_position_test tests/effect_position_test.cpp)
    target_link_libraries(effect_position_test PRIVATE waterengine_core)
    add_test(NAME presentation.effect_position COMMAND effect_position_test)
    add_executable(physical_bindings_test tests/physical_bindings_test.cpp)
    target_link_libraries(physical_bindings_test PRIVATE waterengine_core)
    add_test(NAME input.physical_binds COMMAND physical_bindings_test)
    add_executable(desktop_double_tap_test tests/desktop_double_tap_test.cpp)
    target_include_directories(desktop_double_tap_test PRIVATE src/desktop)
    add_test(NAME input.desktop_double_tap COMMAND desktop_double_tap_test)
    add_executable(confirmed_slow_motion_test tests/confirmed_slow_motion_test.cpp)
    target_include_directories(confirmed_slow_motion_test PRIVATE src/desktop include)
    add_test(NAME presentation.confirmed_slow_motion COMMAND confirmed_slow_motion_test)
    add_executable(declaration_schedule_test tests/declaration_schedule_test.cpp)
    target_include_directories(declaration_schedule_test PRIVATE src/desktop include)
    add_test(NAME presentation.declaration_schedule COMMAND declaration_schedule_test)
    add_executable(scene_weather_test tests/scene_weather_test.cpp)
    target_link_libraries(scene_weather_test PRIVATE waterengine_core)
    add_test(NAME scene.weather_and_sky COMMAND scene_weather_test)
    add_executable(ambient_petal_state_test tests/ambient_petal_state_test.cpp)
    target_link_libraries(ambient_petal_state_test PRIVATE waterengine_core)
    add_test(NAME scene.ambient_petal_state COMMAND ambient_petal_state_test)
    add_executable(plant_wind_test tests/plant_wind_test.cpp)
    target_link_libraries(plant_wind_test PRIVATE waterengine_core)
    add_test(NAME scene.plant_wind COMMAND plant_wind_test)
    add_executable(cinema_timeline_test tests/cinema_timeline_test.cpp)
    target_link_libraries(cinema_timeline_test PRIVATE waterengine_core)
    add_test(NAME cinema.seek_core COMMAND cinema_timeline_test)
add_executable(atmosphere_timeline_test tests/atmosphere_timeline_test.cpp)
target_link_libraries(atmosphere_timeline_test PRIVATE waterengine_core)
add_test(NAME atmosphere.seek_core COMMAND atmosphere_timeline_test)
add_executable(authored_sky_test tests/authored_sky_test.cpp)
target_link_libraries(authored_sky_test PRIVATE waterengine_core)
add_test(NAME atmosphere.authored_sky_core COMMAND authored_sky_test)
add_executable(story_program_test tests/story_program_test.cpp)
target_link_libraries(story_program_test PRIVATE waterengine_core)
add_test(NAME audio.story_program_seek COMMAND story_program_test)
add_executable(story_pcm_test tests/story_pcm_test.cpp)
target_link_libraries(story_pcm_test PRIVATE waterengine_core)
add_test(NAME audio.story_pcm COMMAND story_pcm_test)
add_executable(narration_cinema_test tests/narration_cinema_test.cpp)
target_link_libraries(narration_cinema_test PRIVATE waterengine_core)
add_test(NAME cinema.narration_look_core COMMAND narration_cinema_test)
add_executable(world_pack_test tests/world_pack_test.cpp)
target_link_libraries(world_pack_test PRIVATE waterengine_core)
add_test(NAME core.world_pack COMMAND world_pack_test)
add_executable(plate_projection_test tests/plate_projection_test.cpp)
target_include_directories(plate_projection_test PRIVATE include)
add_test(NAME core.plate_projection_seek COMMAND plate_projection_test)
add_executable(plate_water_math_test tests/plate_water_math_test.cpp)
target_include_directories(plate_water_math_test PRIVATE include)
add_test(NAME core.plate_water_optics_and_school COMMAND plate_water_math_test)
add_executable(plate_fountain_math_test tests/plate_fountain_math_test.cpp)
target_include_directories(plate_fountain_math_test PRIVATE include)
add_test(NAME core.plate_fountain_seek_splash_and_waves COMMAND plate_fountain_math_test)
add_executable(plate_foreground_cinematic_math_test tests/plate_foreground_cinematic_math_test.cpp)
target_include_directories(plate_foreground_cinematic_math_test PRIVATE include)
add_test(NAME core.plate_foreground_cinematic_seek_and_budget COMMAND plate_foreground_cinematic_math_test)
add_executable(editorial_track_test tests/editorial_track_test.cpp)
target_include_directories(editorial_track_test PRIVATE include)
if(MSVC)
    target_compile_options(editorial_track_test PRIVATE /utf-8)
endif()
add_test(NAME cinema.editorial_track_utf8_and_seek COMMAND editorial_track_test)
add_executable(plate_sky_relight_test tests/plate_sky_relight_test.cpp)
target_include_directories(plate_sky_relight_test PRIVATE include)
add_test(NAME cinema.plate_sky_relight_hdr_and_time COMMAND plate_sky_relight_test)
add_executable(flat_plate_math_test tests/flat_plate_math_test.cpp)
target_include_directories(flat_plate_math_test PRIVATE include)
add_test(NAME cinema.flat_plate_affine_effects_and_seek COMMAND flat_plate_math_test)
add_executable(card_world_test tests/card_world_test.cpp)
target_include_directories(card_world_test PRIVATE include)
add_test(NAME cinema.billboard_world_1000_sort_time_atlas COMMAND card_world_test)
add_executable(cloud_sea_test tests/cloud_sea_test.cpp)
target_include_directories(cloud_sea_test PRIVATE include)
add_test(NAME cinema.cloud_sea_grid_tick_budget COMMAND cloud_sea_test)
add_executable(style_front_test tests/style_front_test.cpp)
target_include_directories(style_front_test PRIVATE include)
add_test(NAME cinema.style_front_3d_weights_and_seek COMMAND style_front_test)
    add_executable(touch_preview_test tests/touch_preview_test.cpp)
    target_link_libraries(touch_preview_test PRIVATE waterengine_core)
    add_test(NAME input.touch_preview COMMAND touch_preview_test)
    add_executable(seat_follow_test tests/seat_follow_test.cpp)
    target_link_libraries(seat_follow_test PRIVATE waterengine_core)
    add_test(NAME camera.seat_follow COMMAND seat_follow_test)

    add_executable(camera_occlusion_test tests/camera_occlusion_test.cpp)
    target_link_libraries(camera_occlusion_test PRIVATE waterengine_core)
    add_test(NAME camera.occlusion COMMAND camera_occlusion_test)
    add_executable(actor_motion_test tests/actor_motion_test.cpp)
    target_link_libraries(actor_motion_test PRIVATE waterengine_core)
    add_test(NAME presentation.actor_motion COMMAND actor_motion_test)

    add_executable(vfx_runtime_test tests/vfx_runtime_test.cpp)
    target_link_libraries(vfx_runtime_test PRIVATE waterengine_core)
    add_test(NAME vfx.runtime COMMAND vfx_runtime_test)

    add_executable(session_rollback_test tests/session_rollback_test.cpp)
    target_link_libraries(session_rollback_test PRIVATE waterengine_core)
    add_test(NAME session.rollback COMMAND session_rollback_test)
endif()
