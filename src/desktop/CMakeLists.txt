if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR NOT CMAKE_BUILD_TYPE STREQUAL "Release")
    message(FATAL_ERROR "A04 requires x64 MSVC, single-config Release. See README.")
endif()

set(deps "${PROJECT_SOURCE_DIR}/build/deps")
set(filament "${deps}/filament-1.81.2")
find_package(SDL3 3.4.22 EXACT CONFIG REQUIRED
    PATHS "${deps}/SDL3-3.4.22/cmake" NO_DEFAULT_PATH)
if(NOT EXISTS "${filament}/bin/matc.exe")
    message(FATAL_ERROR "Missing Filament 1.81.2 Windows SDK. See README A04.")
endif()

set(output "${PROJECT_BINARY_DIR}/demo")
set(sample "${CMAKE_CURRENT_SOURCE_DIR}/../sample")
add_custom_command(OUTPUT "${output}/island.filamat"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${output}"
    COMMAND "${filament}/bin/matc.exe" -p desktop -a opengl
        -o "${output}/island.filamat" "${sample}/island.mat"
    DEPENDS "${sample}/island.mat" "${filament}/bin/matc.exe"
    VERBATIM)
foreach(_mat toon toon_alpha toon_mask scene_instanced outline arena_floor hud_overlay vfx_unlit flow_ribbon flow_volume vfx_screen text_card water weather_backdrop celestial_backdrop footstep_dust footstep_stamp)
    set(_plant_dependency)
    if(_mat MATCHES "^(toon|toon_alpha|toon_mask|scene_instanced)$")
        set(_plant_dependency "${CMAKE_CURRENT_SOURCE_DIR}/plant_wind_field.glsl")
    endif()
    if(_mat STREQUAL "water")
        set(_plant_dependency "${CMAKE_CURRENT_SOURCE_DIR}/water_optics_shared.glsl")
    endif()
    if(_mat MATCHES "^(water|vfx_unlit|weather_backdrop)$")
        list(APPEND _plant_dependency "${CMAKE_CURRENT_SOURCE_DIR}/style_front_field.glsl")
    endif()
    add_custom_command(OUTPUT "${output}/${_mat}.filamat"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${output}"
        COMMAND "${filament}/bin/matc.exe" -p desktop -a opengl
            -o "${output}/${_mat}.filamat" "${CMAKE_CURRENT_SOURCE_DIR}/${_mat}.mat"
        DEPENDS "${_mat}.mat" "${filament}/bin/matc.exe" ${_plant_dependency}
        VERBATIM)
endforeach()
add_custom_command(OUTPUT "${output}/scene_instanced_lod.filamat"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${output}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/plant_wind_field.glsl" "${output}/plant_wind_field.glsl"
    COMMAND "${CMAKE_COMMAND}"
        "-DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/scene_instanced.mat"
        "-DCOVERAGE=${CMAKE_CURRENT_SOURCE_DIR}/scene_lod_coverage.fragment"
        "-DOUTPUT=${output}/scene_instanced_lod.generated.mat"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/make_scene_lod_material.cmake"
    COMMAND "${filament}/bin/matc.exe" -p desktop -a opengl
        -o "${output}/scene_instanced_lod.filamat" "${output}/scene_instanced_lod.generated.mat"
    DEPENDS scene_instanced.mat plant_wind_field.glsl scene_lod_coverage.fragment make_scene_lod_material.cmake
        "${filament}/bin/matc.exe"
    VERBATIM)
add_executable(waterengine_desktop main.cpp c02_viewer.cpp filament_kit.cpp filament_spring_bone.cpp filament_vfx.cpp hud_overlay.cpp audio_player.cpp
    "${sample}/scene.cpp" "${sample}/island.cpp"
    "${output}/island.filamat"
    "${output}/toon.filamat" "${output}/toon_alpha.filamat"
    "${output}/outline.filamat" "${output}/arena_floor.filamat"
    "${output}/hud_overlay.filamat" "${output}/vfx_unlit.filamat")
target_compile_options(waterengine_desktop PRIVATE /utf-8)
set_target_properties(waterengine_desktop PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${output}")
target_include_directories(waterengine_desktop PRIVATE "${sample}" "${filament}/include")
target_link_directories(waterengine_desktop PRIVATE "${filament}/lib/x86_64/md")
target_link_libraries(waterengine_desktop PRIVATE waterengine_core SDL3::SDL3
    gltfio_core stb ktxreader dracodec basis_transcoder mikktspace meshoptimizer
    filament backend filabridge filaflat utils geometry shaders bluegl bluevk smol-v zstd
    opengl32 gdi32 user32 shlwapi gdiplus psapi)
if(WATERENGINE_SCRIPT)
    target_link_libraries(waterengine_desktop PRIVATE waterengine_script)
    target_compile_definitions(waterengine_desktop PRIVATE WATERENGINE_HAS_SCRIPT=1)
endif()
target_compile_definitions(waterengine_desktop PRIVATE NOMINMAX SDL_MAIN_HANDLED)
add_custom_command(TARGET waterengine_desktop POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:SDL3::SDL3-shared>" "${output}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${deps}/SDL3-3.4.22/LICENSE.txt" "${output}/SDL3-LICENSE.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${filament}/LICENSE" "${output}/Filament-LICENSE.txt"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${deps}/zstd-LICENSE.txt" "${output}"
    VERBATIM)

if(BUILD_TESTING)
    add_executable(desktop_input_test "${PROJECT_SOURCE_DIR}/tests/desktop_input_test.cpp")
    target_include_directories(desktop_input_test PRIVATE .)
    target_link_libraries(desktop_input_test PRIVATE SDL3::Headers)
    add_test(NAME desktop.input COMMAND desktop_input_test)

    add_executable(desktop_audio_test "${PROJECT_SOURCE_DIR}/tests/desktop_audio_test.cpp" audio_player.cpp)
    target_include_directories(desktop_audio_test PRIVATE .)
    target_link_libraries(desktop_audio_test PRIVATE waterengine_core SDL3::SDL3)
    target_compile_definitions(desktop_audio_test PRIVATE NOMINMAX SDL_MAIN_HANDLED)
    set_target_properties(desktop_audio_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${output}")
    add_custom_command(TARGET desktop_audio_test POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:SDL3::SDL3-shared>" "${output}"
        VERBATIM)
    add_test(NAME desktop.audio_wav COMMAND desktop_audio_test)

    add_executable(desktop_vfx_demo "${PROJECT_SOURCE_DIR}/tests/desktop_vfx_demo.cpp"
        filament_kit.cpp filament_vfx.cpp "${output}/vfx_unlit.filamat")
    target_compile_options(desktop_vfx_demo PRIVATE /utf-8)
    target_include_directories(desktop_vfx_demo PRIVATE . "${filament}/include")
    target_link_directories(desktop_vfx_demo PRIVATE "${filament}/lib/x86_64/md")
    target_link_libraries(desktop_vfx_demo PRIVATE waterengine_core SDL3::SDL3
        gltfio_core stb ktxreader dracodec basis_transcoder mikktspace meshoptimizer
        filament backend filabridge filaflat utils geometry shaders bluegl bluevk smol-v zstd
        opengl32 gdi32 user32 shlwapi)
    target_compile_definitions(desktop_vfx_demo PRIVATE NOMINMAX SDL_MAIN_HANDLED)
    set_target_properties(desktop_vfx_demo PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${output}")
    add_custom_command(TARGET desktop_vfx_demo POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:SDL3::SDL3-shared>" "${output}"
        VERBATIM)
    add_test(NAME desktop.vfx_demo COMMAND desktop_vfx_demo "${output}/vfx_demo.png")
endif()

# Reuse the desktop graphics backend for the generic Lua project runner.
if(TARGET waterengine_runner)
    # Keep these PBR variants with the executable, including in existing packages.
    foreach(_optical glass_slab ice_coverage gpu_debris box_probe_coat plate_surface plate_guard_background plate_cross_fade plate_water_composite plate_school_fish plate_school_clear plate_fountain_tube plate_fountain_droplet plate_cinematic_finish plate_foreground_geometry plate_sky_relight_background plate_sky_relight_water plate_flat_composite flat_layer_procedural painted_world_cards cloud_sea_native)
        set(_inc "${CMAKE_CURRENT_BINARY_DIR}/${_optical}.inc")
        set(_shared_optics)
        if(_optical MATCHES "^(plate_water_composite|plate_fountain_tube|plate_sky_relight_water)$")
            set(_shared_optics "${CMAKE_CURRENT_SOURCE_DIR}/water_optics_shared.glsl")
        endif()
        if(_optical MATCHES "^(flat_layer_procedural|cloud_sea_native)$")
            list(APPEND _shared_optics "${CMAKE_CURRENT_SOURCE_DIR}/procedural_material_lib.glsl")
        endif()
        if(_optical MATCHES "^plate_sky_relight_")
            list(APPEND _shared_optics "${CMAKE_CURRENT_SOURCE_DIR}/plate_sky_relight.glsl")
        endif()
        if(_optical STREQUAL "plate_foreground_geometry")
            set(_shared_optics "${CMAKE_CURRENT_SOURCE_DIR}/plant_wind_field.glsl")
        endif()
        if(_optical MATCHES "^(painted_world_cards|cloud_sea_native)$")
            list(APPEND _shared_optics "${CMAKE_CURRENT_SOURCE_DIR}/style_front_field.glsl")
        endif()
        add_custom_command(OUTPUT "${_inc}"
            COMMAND "${filament}/bin/matc.exe" -p desktop -a opengl -f header
                -o "${_inc}" "${CMAKE_CURRENT_SOURCE_DIR}/${_optical}.mat"
            DEPENDS "${_optical}.mat" "${filament}/bin/matc.exe" ${_shared_optics} VERBATIM)
        add_custom_target(runner_${_optical} DEPENDS "${_inc}")
        add_dependencies(waterengine_runner runner_${_optical})
    endforeach()
    target_include_directories(waterengine_runner PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
    if(WIN32)
        enable_language(RC)
        set(we_runner_icon_asset "${WATERENGINE_ROOT}/tools/branding/water-engine.ico")
        set(we_runner_icon_rc "${CMAKE_CURRENT_BINARY_DIR}/runner_icon.rc")
        configure_file(runner_icon.rc.in "${we_runner_icon_rc}" @ONLY)
        set_source_files_properties("${we_runner_icon_rc}" PROPERTIES OBJECT_DEPENDS "${we_runner_icon_asset}")
        target_sources(waterengine_runner PRIVATE "${we_runner_icon_rc}")
    endif()
    target_sources(waterengine_runner PRIVATE runner_desktop.cpp plate_png_adapter.cpp hud_overlay.cpp filament_kit.cpp filament_vfx.cpp filament_flow_ribbons.cpp filament_text_cards.cpp filament_spring_bone.cpp audio_player.cpp
        "${output}/hud_overlay.filamat" "${output}/arena_floor.filamat" "${output}/scene_instanced.filamat" "${output}/scene_instanced_lod.filamat" "${output}/text_card.filamat" "${output}/water.filamat")
    target_compile_definitions(waterengine_runner PRIVATE WATERENGINE_RUNNER_DESKTOP=1 NOMINMAX SDL_MAIN_HANDLED)
    target_compile_options(waterengine_runner PRIVATE /utf-8)
    target_include_directories(waterengine_runner PRIVATE . "${filament}/include")
    target_link_directories(waterengine_runner PRIVATE "${filament}/lib/x86_64/md")
    target_link_libraries(waterengine_runner PRIVATE SDL3::SDL3
        gltfio_core uberarchive uberzlib stb ktxreader dracodec basis_transcoder mikktspace meshoptimizer
        filament backend filabridge filaflat utils geometry shaders bluegl bluevk smol-v zstd
        opengl32 gdi32 user32 shlwapi gdiplus windowscodecs ole32)
    add_custom_target(waterengine_runner_desktop_assets
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:SDL3::SDL3-shared>" "${PROJECT_BINARY_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${output}/hud_overlay.filamat" "${PROJECT_BINARY_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${output}/arena_floor.filamat" "${PROJECT_BINARY_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${output}/toon.filamat" "${PROJECT_BINARY_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${output}/toon_alpha.filamat" "${PROJECT_BINARY_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${output}/toon_mask.filamat" "${PROJECT_BINARY_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${output}/scene_instanced.filamat" "${PROJECT_BINARY_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${output}/scene_instanced_lod.filamat" "${PROJECT_BINARY_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${output}/vfx_unlit.filamat" "${PROJECT_BINARY_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${output}/flow_ribbon.filamat" "${PROJECT_BINARY_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${output}/flow_volume.filamat" "${PROJECT_BINARY_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${output}/vfx_screen.filamat" "${PROJECT_BINARY_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${output}/text_card.filamat" "${PROJECT_BINARY_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${output}/water.filamat" "${PROJECT_BINARY_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${output}/weather_backdrop.filamat" "${PROJECT_BINARY_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${output}/celestial_backdrop.filamat" "${PROJECT_BINARY_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${output}/footstep_dust.filamat" "${PROJECT_BINARY_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${output}/footstep_stamp.filamat" "${PROJECT_BINARY_DIR}"
        DEPENDS "${output}/celestial_backdrop.filamat" "${output}/footstep_dust.filamat" "${output}/footstep_stamp.filamat" "${output}/flow_ribbon.filamat" "${output}/flow_volume.filamat" "${output}/vfx_screen.filamat" "${output}/text_card.filamat" "${output}/water.filamat" "${output}/weather_backdrop.filamat" "${output}/toon_mask.filamat" "${output}/scene_instanced.filamat" "${output}/scene_instanced_lod.filamat" "${output}/vfx_unlit.filamat" "${output}/hud_overlay.filamat" "${output}/arena_floor.filamat"
            "${output}/toon.filamat" "${output}/toon_alpha.filamat"
        VERBATIM)
    add_dependencies(waterengine_runner waterengine_runner_desktop_assets)
    if(BUILD_TESTING)
        add_executable(reflection_probe_selector_test "${WATERENGINE_ROOT}/tests/reflection_probe_selector_test.cpp")
        target_compile_features(reflection_probe_selector_test PRIVATE cxx_std_20)
        target_include_directories(reflection_probe_selector_test PRIVATE "${WATERENGINE_ROOT}/src/script")
        add_test(NAME runner.reflection_probe_selector COMMAND reflection_probe_selector_test)
        add_executable(scene_batch_test "${WATERENGINE_ROOT}/tests/scene_batch_test.cpp")
        target_compile_features(scene_batch_test PRIVATE cxx_std_20)
        target_include_directories(scene_batch_test PRIVATE . "${filament}/include" "${WATERENGINE_ROOT}/include")
        add_test(NAME scene.batch_lod COMMAND scene_batch_test)
        find_program(WE_PY_LAUNCHER py)
        if(WE_PY_LAUNCHER)
            add_test(NAME assets.character_tier COMMAND "${WE_PY_LAUNCHER}" -3 -B
                "${WATERENGINE_ROOT}/tools/assets/test_character_tier.py")
            add_test(NAME runner.glb_contract COMMAND "${WE_PY_LAUNCHER}" -3 -B
                "${WATERENGINE_ROOT}/tests/desktop_glb_contract.py"
                "$<TARGET_FILE:waterengine_runner>" "${PROJECT_BINARY_DIR}")
            set_tests_properties(runner.glb_contract PROPERTIES TIMEOUT 150 SKIP_RETURN_CODE 77)
        endif()
        add_test(NAME runner.reflection_probes COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DTEMPLATE_DIR=${WATERENGINE_ROOT}/templates/scene-radiance"
            "-DWORK=${PROJECT_BINARY_DIR}/reflection-probes-contract"
            -P "${WATERENGINE_ROOT}/tests/reflection_probes.cmake")
        set_tests_properties(runner.reflection_probes PROPERTIES TIMEOUT 70)
        add_executable(desktop_render_budget_test "${WATERENGINE_ROOT}/tests/desktop_render_budget_test.cpp")
        target_include_directories(desktop_render_budget_test PRIVATE .)
        target_compile_features(desktop_render_budget_test PRIVATE cxx_std_20)
        add_test(NAME runner.desktop_render_budget COMMAND desktop_render_budget_test)
        add_test(NAME runner.desktop_adaptive_scale COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DTEMPLATE_DIR=${WATERENGINE_ROOT}/templates/studio-3d"
            "-DWORK=${PROJECT_BINARY_DIR}/adaptive-scale-contract"
            -P "${WATERENGINE_ROOT}/tests/desktop_adaptive_scale.cmake")
        set_tests_properties(runner.desktop_adaptive_scale PROPERTIES TIMEOUT 65)
        add_executable(runner_framing_test "${WATERENGINE_ROOT}/tests/runner_framing_test.cpp")
        target_include_directories(runner_framing_test PRIVATE . "${filament}/include")
        target_compile_features(runner_framing_test PRIVATE cxx_std_20)
        target_compile_definitions(runner_framing_test PRIVATE NOMINMAX)
        add_test(NAME runner.framing COMMAND runner_framing_test)
        add_test(NAME runner.scene_pbr COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>" "-DTEMPLATE_DIR=${WATERENGINE_ROOT}/templates/scene-pbr"
            "-DWORK=${PROJECT_BINARY_DIR}/pbr_contract" -P "${WATERENGINE_ROOT}/tests/scene_pbr.cmake")
        set_tests_properties(runner.scene_pbr PROPERTIES TIMEOUT 35)
        add_test(NAME runner.scene_camera_occlusion COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>" "-DTEMPLATE_DIR=${WATERENGINE_ROOT}/templates/scene-pbr"
            "-DWORK=${PROJECT_BINARY_DIR}/camera-occlusion-contract" -P "${WATERENGINE_ROOT}/tests/scene_camera_occlusion.cmake")
        add_test(NAME runner.scene_radiance COMMAND "${CMAKE_COMMAND}"
        "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
        "-DTEMPLATE_DIR=${WATERENGINE_ROOT}/templates/scene-radiance"
        "-DWORK=${PROJECT_BINARY_DIR}/radiance-contract"
        -P "${WATERENGINE_ROOT}/tests/scene_radiance.cmake")
        add_test(NAME runner.studio_render_profile COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DTEMPLATE_DIR=${WATERENGINE_ROOT}/templates/studio-3d"
            "-DWORK=${PROJECT_BINARY_DIR}/studio-profile-contract"
            -P "${WATERENGINE_ROOT}/tests/studio_render_profile.cmake")
        set_tests_properties(runner.studio_render_profile PROPERTIES TIMEOUT 100)
        add_test(NAME runner.desktop_world_scale COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DTEMPLATE_DIR=${WATERENGINE_ROOT}/templates/studio-3d"
            "-DWORK=${PROJECT_BINARY_DIR}/desktop-world-scale-contract"
            -P "${WATERENGINE_ROOT}/tests/desktop_world_scale.cmake")
        set_tests_properties(runner.desktop_world_scale PROPERTIES TIMEOUT 60)
        add_test(NAME runner.screenshot_export COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DTEMPLATE_DIR=${WATERENGINE_ROOT}/templates/studio-3d"
            "-DWORK=${PROJECT_BINARY_DIR}/screenshot-ui-contract"
            -P "${WATERENGINE_ROOT}/tests/desktop_screenshot.cmake")
        set_tests_properties(runner.screenshot_export PROPERTIES TIMEOUT 55)
        add_test(NAME runner.first_person COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DTEMPLATE_DIR=${WATERENGINE_ROOT}/templates/studio-3d"
            "-DWORK=${PROJECT_BINARY_DIR}/first-person-contract"
            -P "${WATERENGINE_ROOT}/tests/desktop_first_person.cmake")
        set_tests_properties(runner.first_person PROPERTIES TIMEOUT 55)
        add_test(NAME runner.scene_models COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DTEMPLATE_DIR=${WATERENGINE_ROOT}/templates/studio-3d"
            "-DWORK=${PROJECT_BINARY_DIR}/scene-models-contract"
            -P "${WATERENGINE_ROOT}/tests/desktop_scene_models.cmake")
        set_tests_properties(runner.scene_models PROPERTIES TIMEOUT 55)
        add_test(NAME runner.text_cards COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DTEMPLATE_DIR=${WATERENGINE_ROOT}/templates/studio-3d"
            "-DWORK=${PROJECT_BINARY_DIR}/text-cards-contract"
            -P "${WATERENGINE_ROOT}/tests/desktop_text_cards.cmake")
        set_tests_properties(runner.text_cards PROPERTIES TIMEOUT 65)
        add_test(NAME runner.lens_dof COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DTEMPLATE_DIR=${WATERENGINE_ROOT}/templates/studio-3d"
            "-DWORK=${PROJECT_BINARY_DIR}/lens-dof-contract"
            -P "${WATERENGINE_ROOT}/tests/desktop_lens_dof.cmake")
        set_tests_properties(runner.lens_dof PROPERTIES TIMEOUT 75)
        add_test(NAME runner.director_post COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DTEMPLATE_DIR=${WATERENGINE_ROOT}/templates/studio-3d"
            "-DWORK=${PROJECT_BINARY_DIR}/director-post-contract"
            -P "${WATERENGINE_ROOT}/tests/desktop_director_post.cmake")
        set_tests_properties(runner.director_post PROPERTIES TIMEOUT 75)
        add_test(NAME runner.motion_bloom COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DTEMPLATE_DIR=${WATERENGINE_ROOT}/templates/studio-3d"
            "-DWORK=${PROJECT_BINARY_DIR}/motion-bloom-contract"
            -P "${WATERENGINE_ROOT}/tests/desktop_motion_bloom.cmake")
        set_tests_properties(runner.motion_bloom PROPERTIES TIMEOUT 75)
        add_test(NAME runner.camera_lens COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DTEMPLATE_DIR=${WATERENGINE_ROOT}/templates/studio-3d"
            "-DWORK=${PROJECT_BINARY_DIR}/camera-lens-contract"
            -P "${WATERENGINE_ROOT}/tests/desktop_camera_lens.cmake")
        set_tests_properties(runner.camera_lens PROPERTIES TIMEOUT 75)
        add_test(NAME runner.cinema_show COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DFIXTURE=${WATERENGINE_ROOT}/tests/fixtures/w6-cinema-show"
            "-DWORK=${PROJECT_BINARY_DIR}/w6-cinema-show"
            -P "${WATERENGINE_ROOT}/tests/desktop_cinema_show.cmake")
        set_tests_properties(runner.cinema_show PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)

        add_test(NAME runner.character_stage COMMAND "${CMAKE_COMMAND}"
            -DRUNNER=$<TARGET_FILE:waterengine_runner>
            -DFIXTURE=${WATERENGINE_ROOT}/tests/fixtures/w14-character-stage
            -DWORK=${PROJECT_BINARY_DIR}/w14-character-stage
            -P "${WATERENGINE_ROOT}/tests/desktop_character_stage.cmake")
        add_test(NAME runner.desktop_character_contacts COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DWORK=${CMAKE_BINARY_DIR}/desktop-character-contacts"
            "-DFIXTURE=${WATERENGINE_ROOT}/tests/fixtures/we11-character-contacts"
            -P "${WATERENGINE_ROOT}/tests/desktop_character_contacts.cmake")
        set_tests_properties(runner.desktop_character_contacts PROPERTIES TIMEOUT 200 RUN_SERIAL TRUE)
        add_test(NAME runner.desktop_scene_lod COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DWORK=${PROJECT_BINARY_DIR}/desktop-scene-lod"
            "-DFIXTURE=${WATERENGINE_ROOT}/tests/fixtures/we12-scene-lod"
            -P "${WATERENGINE_ROOT}/tests/desktop_scene_lod.cmake")
        set_tests_properties(runner.desktop_scene_lod PROPERTIES TIMEOUT 200 RUN_SERIAL TRUE)
        set_tests_properties(runner.character_stage PROPERTIES TIMEOUT 200 RUN_SERIAL TRUE)

        add_test(NAME runner.show_footsteps COMMAND "${CMAKE_COMMAND}"
            -DRUNNER=$<TARGET_FILE:waterengine_runner>
            -DFIXTURE=${WATERENGINE_ROOT}/tests/fixtures/w15-show-footsteps
            -DWORK=${PROJECT_BINARY_DIR}/w15-show-footsteps
            -P "${WATERENGINE_ROOT}/tests/desktop_show_footsteps.cmake")
        set_tests_properties(runner.show_footsteps PROPERTIES TIMEOUT 200 RUN_SERIAL TRUE)
        add_test(NAME runner.day_cycle COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DFIXTURE=${WATERENGINE_ROOT}/tests/fixtures/w7-day-rain"
            "-DWORK=${PROJECT_BINARY_DIR}/w7-day-rain"
            -P "${WATERENGINE_ROOT}/tests/desktop_day_cycle.cmake")
        set_tests_properties(runner.day_cycle PROPERTIES TIMEOUT 190 RUN_SERIAL TRUE)
        add_test(NAME runner.celestial_cycle COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DFIXTURE=${WATERENGINE_ROOT}/tests/fixtures/w17-celestial"
            "-DWORK=${PROJECT_BINARY_DIR}/w17-celestial"
            -P "${WATERENGINE_ROOT}/tests/desktop_celestial_cycle.cmake")
        set_tests_properties(runner.celestial_cycle PROPERTIES TIMEOUT 140 RUN_SERIAL TRUE)
        add_test(NAME runner.story_audio COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DPCM=$<TARGET_FILE:story_pcm_test>"
            "-DBASE=${WATERENGINE_ROOT}/tests/fixtures/w6-cinema-show"
            "-DWORK=${PROJECT_BINARY_DIR}/w9-story-audio"
            -P "${WATERENGINE_ROOT}/tests/desktop_story_audio.cmake")
        set_tests_properties(runner.story_audio PROPERTIES TIMEOUT 190 RUN_SERIAL TRUE)
        if(WE_PY_LAUNCHER)
            add_test(NAME runner.story_audio_v2 COMMAND "${WE_PY_LAUNCHER}" -3 -B
                "${WATERENGINE_ROOT}/tests/desktop_story_audio_v2.py"
                --runner "$<TARGET_FILE:waterengine_runner>"
                --base "${WATERENGINE_ROOT}/tests/fixtures/w6-cinema-show"
                --work "${PROJECT_BINARY_DIR}/w19-story-program"
                --baker "${WATERENGINE_ROOT}/tools/assets/bake_contact_audio.py")
            set_tests_properties(runner.story_audio_v2 PROPERTIES TIMEOUT 160 RUN_SERIAL TRUE)
            add_test(NAME runner.plate_compositor COMMAND "${WE_PY_LAUNCHER}" -3 -B
                "${WATERENGINE_ROOT}/tests/desktop_plate_compositor.py"
                --runner "$<TARGET_FILE:waterengine_runner>"
                --fixture "${WATERENGINE_ROOT}/tests/fixtures/w20-depth-plates"
                --work "${PROJECT_BINARY_DIR}/w20-depth-plates")
            set_tests_properties(runner.plate_compositor PROPERTIES TIMEOUT 155 RUN_SERIAL TRUE)
            add_test(NAME runner.plate_water_optics COMMAND "${WE_PY_LAUNCHER}" -3 -B
                "${WATERENGINE_ROOT}/tests/desktop_plate_water.py"
                --runner "$<TARGET_FILE:waterengine_runner>"
                --fixture "${WATERENGINE_ROOT}/tests/fixtures/w21-pond-canal"
                --work "${PROJECT_BINARY_DIR}/w21-pond-canal")
            set_tests_properties(runner.plate_water_optics PROPERTIES TIMEOUT 210 RUN_SERIAL TRUE)
            add_test(NAME runner.plate_fountain_optics COMMAND "${WE_PY_LAUNCHER}" -3 -B
                "${WATERENGINE_ROOT}/tests/desktop_plate_fountain.py"
                --runner "$<TARGET_FILE:waterengine_runner>"
                --fixture "${WATERENGINE_ROOT}/tests/fixtures/w22-court-cascade"
                --work "${PROJECT_BINARY_DIR}/w22-court-cascade")
            set_tests_properties(runner.plate_fountain_optics PROPERTIES TIMEOUT 230 RUN_SERIAL TRUE)
            add_test(NAME runner.plate_foreground_cinematic_windows COMMAND "${WE_PY_LAUNCHER}" -3 -B
                "${WATERENGINE_ROOT}/tests/desktop_plate_foreground_cinema.py"
                --runner "$<TARGET_FILE:waterengine_runner>"
                --fixture "${WATERENGINE_ROOT}/tests/fixtures/w20-depth-plates"
                --overlay "${WATERENGINE_ROOT}/tests/fixtures/w23-w24-foreground-cinema"
                --work "${CMAKE_BINARY_DIR}/plate_foreground_cinema_witness")
            set_tests_properties(runner.plate_foreground_cinematic_windows PROPERTIES TIMEOUT 245 RUN_SERIAL TRUE)
            add_test(NAME runner.title_card_v1_windows COMMAND "${WE_PY_LAUNCHER}" -3 -B
                "${WATERENGINE_ROOT}/tests/desktop_title_card.py"
                --runner "$<TARGET_FILE:waterengine_runner>"
                --base "${WATERENGINE_ROOT}/tests/fixtures/w20-depth-plates"
                --plates-overlay "${WATERENGINE_ROOT}/tests/fixtures/w23-w24-foreground-cinema"
                --editorial-overlay "${WATERENGINE_ROOT}/tests/fixtures/w25-title-card"
                --work "${CMAKE_BINARY_DIR}/editorial-title-card-witness")
            set_tests_properties(runner.title_card_v1_windows PROPERTIES TIMEOUT 210 RUN_SERIAL TRUE)
            add_test(NAME runner.plate_sky_relight_windows COMMAND "${WE_PY_LAUNCHER}" -3 -B
                "${WATERENGINE_ROOT}/tests/desktop_plate_sky_relight.py"
                --runner "$<TARGET_FILE:waterengine_runner>"
                --fixture "${WATERENGINE_ROOT}/tests/fixtures/w21-pond-canal"
                --work "${CMAKE_BINARY_DIR}/plate_sky_relight_witness")
            set_tests_properties(runner.plate_sky_relight_windows PROPERTIES TIMEOUT 230 RUN_SERIAL TRUE)
            add_test(NAME cinema.film_export_clock_author COMMAND "${WE_PY_LAUNCHER}" -3 -B
                "${WATERENGINE_ROOT}/tools/cinema/film-export-v1/film_export_math.py")
            add_test(NAME runner.film_export_native_window COMMAND "${WE_PY_LAUNCHER}" -3 -B
                "${WATERENGINE_ROOT}/tests/desktop_film_export.py"
                --runner "$<TARGET_FILE:waterengine_runner>"
                --exporter "${WATERENGINE_ROOT}/tools/cinema/film-export-v1/film_export.py"
                --fixture "${WATERENGINE_ROOT}/tests/fixtures/w20-depth-plates"
                --work "${CMAKE_BINARY_DIR}/film_export_native_witness")
            set_tests_properties(runner.film_export_native_window PROPERTIES TIMEOUT 95 RUN_SERIAL TRUE)
            add_test(NAME runner.flat_layer_native_windows COMMAND "${WE_PY_LAUNCHER}" -3 -B
                "${WATERENGINE_ROOT}/tests/desktop_flat_layers.py"
                --runner "$<TARGET_FILE:waterengine_runner>"
                --fixture "${WATERENGINE_ROOT}/tests/fixtures/w20-depth-plates"
                --work "${CMAKE_BINARY_DIR}/flat-layer-witness")
            set_tests_properties(runner.flat_layer_native_windows PROPERTIES TIMEOUT 145 RUN_SERIAL TRUE)
            add_test(NAME runner.caption_karaoke_native_windows COMMAND "${WE_PY_LAUNCHER}" -3 -B
                "${WATERENGINE_ROOT}/tests/desktop_karaoke_caption.py"
                --runner "$<TARGET_FILE:waterengine_runner>"
                --fixture "${WATERENGINE_ROOT}/tests/fixtures/w20-depth-plates"
                --flow "${WATERENGINE_ROOT}/tools/cinema/caption-karaoke-v1/caption_karaoke_flow.lua"
                --work "${CMAKE_BINARY_DIR}/caption-karaoke-witness")
            set_tests_properties(runner.caption_karaoke_native_windows PROPERTIES TIMEOUT 145 RUN_SERIAL TRUE)
            add_test(NAME cinema.style_library_author COMMAND "${WE_PY_LAUNCHER}" -3 -B
                "${WATERENGINE_ROOT}/tools/cinema/style-library-v1/verify_style_library.py")
            add_test(NAME runner.procedural_material_lib_windows COMMAND "${WE_PY_LAUNCHER}" -3 -B
                "${WATERENGINE_ROOT}/tests/desktop_procedural_library.py"
                --runner "$<TARGET_FILE:waterengine_runner>"
                --base "${WATERENGINE_ROOT}/tests/fixtures/w20-depth-plates"
                --work "${CMAKE_BINARY_DIR}/procedural-native-witness")
            set_tests_properties(runner.procedural_material_lib_windows PROPERTIES TIMEOUT 220 RUN_SERIAL TRUE)
            add_test(NAME runner.painted_card_world_windows COMMAND "${WE_PY_LAUNCHER}" -3 -B
                "${WATERENGINE_ROOT}/tests/desktop_card_world.py"
                --runner "$<TARGET_FILE:waterengine_runner>"
                --fixture "${WATERENGINE_ROOT}/tests/fixtures/w20-depth-plates"
                --work "${CMAKE_BINARY_DIR}/painted-card-native-witness" --synthetic)
            set_tests_properties(runner.painted_card_world_windows PROPERTIES TIMEOUT 145 RUN_SERIAL TRUE)
            add_test(NAME runner.cloud_sea_windows COMMAND "${WE_PY_LAUNCHER}" -3 -B
                "${WATERENGINE_ROOT}/tests/desktop_cloud_sea.py"
                --runner "$<TARGET_FILE:waterengine_runner>"
                --fixture "${WATERENGINE_ROOT}/tests/fixtures/w20-depth-plates"
                --work "${CMAKE_BINARY_DIR}/cloud-sea-native-witness")
            set_tests_properties(runner.cloud_sea_windows PROPERTIES TIMEOUT 220 RUN_SERIAL TRUE)
        add_test(NAME runner.style_front_world_windows COMMAND "${WE_PY_LAUNCHER}" -3 -B
            "${WATERENGINE_ROOT}/tests/desktop_style_front.py" --runner $<TARGET_FILE:waterengine_runner>
            --fixture "${WATERENGINE_ROOT}/tests/fixtures/w20-depth-plates" --work "${PROJECT_BINARY_DIR}/style-front-native-witness")
        set_tests_properties(runner.style_front_world_windows PROPERTIES TIMEOUT 160 RUN_SERIAL TRUE)
        endif()
        add_test(NAME runner.cinema_narration COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DBASE=${WATERENGINE_ROOT}/tests/fixtures/w6-cinema-show"
            "-DFIXTURE=${WATERENGINE_ROOT}/tests/fixtures/w10-narration"
            "-DWORK=${PROJECT_BINARY_DIR}/w10-narration"
            -P "${WATERENGINE_ROOT}/tests/desktop_cinema_narration.cmake")
        set_tests_properties(runner.cinema_narration PROPERTIES TIMEOUT 190 RUN_SERIAL TRUE)
        add_test(NAME runner.world_pack COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DFIXTURE=${WATERENGINE_ROOT}/tests/fixtures/w1-world-pack"
            "-DWORK=${PROJECT_BINARY_DIR}/w1-world-pack"
            -P "${WATERENGINE_ROOT}/tests/desktop_world_pack.cmake")
        set_tests_properties(runner.world_pack PROPERTIES TIMEOUT 190 RUN_SERIAL TRUE)
        add_test(NAME runner.wind COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DTEMPLATE_DIR=${WATERENGINE_ROOT}/templates/studio-3d"
            "-DWORK=${PROJECT_BINARY_DIR}/wind-contract"
            -P "${WATERENGINE_ROOT}/tests/desktop_wind.cmake")
        set_tests_properties(runner.wind PROPERTIES TIMEOUT 75)
        add_test(NAME runner.ambient_particles COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DTEMPLATE_DIR=${WATERENGINE_ROOT}/templates/studio-3d"
            "-DWORK=${PROJECT_BINARY_DIR}/ambient-particles-contract"
            -P "${WATERENGINE_ROOT}/tests/desktop_ambient_particles.cmake")
        set_tests_properties(runner.ambient_particles PROPERTIES TIMEOUT 120)
        add_test(NAME runner.toon_translucency COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DTEMPLATE_DIR=${WATERENGINE_ROOT}/templates/studio-3d"
            "-DWORK=${PROJECT_BINARY_DIR}/toon-translucency-contract"
            -P "${WATERENGINE_ROOT}/tests/desktop_toon_translucency.cmake")
        set_tests_properties(runner.toon_translucency PROPERTIES TIMEOUT 75)
        add_test(NAME runner.toon_wetness COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DTEMPLATE_DIR=${WATERENGINE_ROOT}/templates/studio-3d"
            "-DWORK=${PROJECT_BINARY_DIR}/toon-wetness-contract"
            -P "${WATERENGINE_ROOT}/tests/desktop_toon_wetness.cmake")
        set_tests_properties(runner.toon_wetness PROPERTIES TIMEOUT 75)
        add_test(NAME runner.toon_emissive_pulse COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DTEMPLATE_DIR=${WATERENGINE_ROOT}/templates/studio-3d"
            "-DWORK=${PROJECT_BINARY_DIR}/toon-emissive-pulse-contract"
            -P "${WATERENGINE_ROOT}/tests/desktop_toon_emissive_pulse.cmake")
        set_tests_properties(runner.toon_emissive_pulse PROPERTIES TIMEOUT 110)
        add_test(NAME runner.toon_cutout COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DTEMPLATE_DIR=${WATERENGINE_ROOT}/templates/studio-3d"
            "-DWORK=${PROJECT_BINARY_DIR}/toon-cutout-contract"
            -P "${WATERENGINE_ROOT}/tests/desktop_toon_cutout.cmake")
        set_tests_properties(runner.toon_cutout PROPERTIES TIMEOUT 100)
        add_test(NAME runner.toon_surface_variants COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DTEMPLATE_DIR=${WATERENGINE_ROOT}/templates/studio-3d"
            "-DWORK=${PROJECT_BINARY_DIR}/toon-surface-variants-contract"
            -P "${WATERENGINE_ROOT}/tests/desktop_toon_surface_variants.cmake")
        set_tests_properties(runner.toon_surface_variants PROPERTIES TIMEOUT 110)
        add_test(NAME runner.w2_bankside COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DTEMPLATE_DIR=${WATERENGINE_ROOT}/tests/fixtures/w2-bankside"
            "-DWORK=${PROJECT_BINARY_DIR}/w2-bankside-contract"
            -P "${WATERENGINE_ROOT}/tests/desktop_w2_bankside.cmake")
        set_tests_properties(runner.w2_bankside PROPERTIES TIMEOUT 160 RUN_SERIAL TRUE)
        add_test(NAME runner.stage_grade_styles COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DTEMPLATE_DIR=${WATERENGINE_ROOT}/templates/studio-3d"
            "-DWORK=${PROJECT_BINARY_DIR}/stage-grade-styles-contract"
            -P "${WATERENGINE_ROOT}/tests/desktop_stage_grade_styles.cmake")
        set_tests_properties(runner.stage_grade_styles PROPERTIES TIMEOUT 180)
        add_test(NAME runner.grade_lut COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DTEMPLATE_DIR=${WATERENGINE_ROOT}/templates/studio-3d"
            "-DLUT_FILE=${WATERENGINE_ROOT}/tests/assets/grade_warm_9.wegclut"
            "-DWORK=${PROJECT_BINARY_DIR}/grade-lut-contract"
            -P "${WATERENGINE_ROOT}/tests/desktop_grade_lut.cmake")
        set_tests_properties(runner.grade_lut PROPERTIES TIMEOUT 180)
        add_test(NAME runner.water_surface COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DTEMPLATE_DIR=${WATERENGINE_ROOT}/templates/studio-3d"
            "-DWORK=${PROJECT_BINARY_DIR}/water-surface-contract"
            -P "${WATERENGINE_ROOT}/tests/desktop_water_surface.cmake")
        set_tests_properties(runner.water_surface PROPERTIES TIMEOUT 120)
        add_test(NAME runner.water_second_scene COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DTEMPLATE_DIR=${WATERENGINE_ROOT}/templates/atmosphere-preview"
            "-DWORK=${PROJECT_BINARY_DIR}/water-second-scene-contract"
            -P "${WATERENGINE_ROOT}/tests/desktop_water_second_scene.cmake")
        set_tests_properties(runner.water_second_scene PROPERTIES TIMEOUT 120)
        add_test(NAME runner.w3_water_optics COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DTEMPLATE_DIR=${WATERENGINE_ROOT}/tests/fixtures/w3-two-basin"
            "-DWORK=${PROJECT_BINARY_DIR}/w3-water-optics"
            -P "${WATERENGINE_ROOT}/tests/desktop_w3_water_optics.cmake")
        set_tests_properties(runner.w3_water_optics PROPERTIES TIMEOUT 175 RUN_SERIAL TRUE)
        add_test(NAME runner.w5_peach_regions COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DTEMPLATE_DIR=${WATERENGINE_ROOT}/tests/fixtures/w5-peach-grove"
            "-DWORK=${PROJECT_BINARY_DIR}/w5-peach-grove"
            -P "${WATERENGINE_ROOT}/tests/desktop_w5_peach_regions.cmake")
        set_tests_properties(runner.w5_peach_regions PROPERTIES TIMEOUT 175 RUN_SERIAL TRUE)
        add_test(NAME runner.w4_plant_field COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DTEMPLATE_DIR=${WATERENGINE_ROOT}/tests/fixtures/w4-plant-field"
            "-DWORK=${PROJECT_BINARY_DIR}/w4-plant-field"
            -P "${WATERENGINE_ROOT}/tests/desktop_w4_plant_field.cmake")
        set_tests_properties(runner.w4_plant_field PROPERTIES TIMEOUT 175 RUN_SERIAL TRUE)
    add_test(NAME runner.desktop COMMAND waterengine_runner
            --game "${WATERENGINE_ROOT}/templates/lua-game" --desktop-smoke)
        set_tests_properties(runner.desktop PROPERTIES
            PASS_REGULAR_EXPRESSION "WATERENGINE_GRAPHICS_OK id=my_lua_game frames=3"
            TIMEOUT 20)
    endif()
endif()

# Stage 2 cinematic track: engine-owned offline CPU path tracer (first slice).
if(WIN32 AND EXISTS "${PROJECT_SOURCE_DIR}/src/render/pathtrace_offline.cpp")
    add_executable(waterengine_pathtrace "${PROJECT_SOURCE_DIR}/src/render/pathtrace_offline.cpp")
    target_compile_options(waterengine_pathtrace PRIVATE /utf-8)
    target_compile_definitions(waterengine_pathtrace PRIVATE NOMINMAX SDL_MAIN_HANDLED)
    target_link_libraries(waterengine_pathtrace PRIVATE SDL3::SDL3)
    set_target_properties(waterengine_pathtrace PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
    add_custom_command(TARGET waterengine_pathtrace POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:SDL3::SDL3-shared>" "${PROJECT_BINARY_DIR}"
        VERBATIM)
    if(BUILD_TESTING AND EXISTS "${WATERENGINE_ROOT}/tests/pathtrace_smoke.cmake")
        add_test(NAME runner.pathtrace_smoke COMMAND "${CMAKE_COMMAND}"
            "-DPTRACE=$<TARGET_FILE:waterengine_pathtrace>"
            "-DGAME_DIR=${WATERENGINE_ROOT}/templates/studio-3d"
            "-DWORK=${PROJECT_BINARY_DIR}/pathtrace-contract"
            -P "${WATERENGINE_ROOT}/tests/pathtrace_smoke.cmake")
        set_tests_properties(runner.pathtrace_smoke PROPERTIES TIMEOUT 90)
    endif()
endif()
