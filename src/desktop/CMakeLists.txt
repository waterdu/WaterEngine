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
foreach(_mat toon toon_alpha toon_mask outline arena_floor hud_overlay vfx_unlit)
    add_custom_command(OUTPUT "${output}/${_mat}.filamat"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${output}"
        COMMAND "${filament}/bin/matc.exe" -p desktop -a opengl
            -o "${output}/${_mat}.filamat" "${CMAKE_CURRENT_SOURCE_DIR}/${_mat}.mat"
        DEPENDS "${_mat}.mat" "${filament}/bin/matc.exe"
        VERBATIM)
endforeach()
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
    if(WIN32)
        enable_language(RC)
        set(we_runner_icon_asset "${WATERENGINE_ROOT}/tools/branding/water-engine.ico")
        set(we_runner_icon_rc "${CMAKE_CURRENT_BINARY_DIR}/runner_icon.rc")
        configure_file(runner_icon.rc.in "${we_runner_icon_rc}" @ONLY)
        set_source_files_properties("${we_runner_icon_rc}" PROPERTIES OBJECT_DEPENDS "${we_runner_icon_asset}")
        target_sources(waterengine_runner PRIVATE "${we_runner_icon_rc}")
    endif()
    target_sources(waterengine_runner PRIVATE runner_desktop.cpp hud_overlay.cpp filament_kit.cpp filament_vfx.cpp filament_spring_bone.cpp audio_player.cpp
        "${output}/hud_overlay.filamat" "${output}/arena_floor.filamat")
    target_compile_definitions(waterengine_runner PRIVATE WATERENGINE_RUNNER_DESKTOP=1 NOMINMAX SDL_MAIN_HANDLED)
    target_compile_options(waterengine_runner PRIVATE /utf-8)
    target_include_directories(waterengine_runner PRIVATE . "${filament}/include")
    target_link_directories(waterengine_runner PRIVATE "${filament}/lib/x86_64/md")
    target_link_libraries(waterengine_runner PRIVATE SDL3::SDL3
        gltfio_core uberarchive uberzlib stb ktxreader dracodec basis_transcoder mikktspace meshoptimizer
        filament backend filabridge filaflat utils geometry shaders bluegl bluevk smol-v zstd
        opengl32 gdi32 user32 shlwapi gdiplus)
    add_custom_target(waterengine_runner_desktop_assets
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:SDL3::SDL3-shared>" "${PROJECT_BINARY_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${output}/hud_overlay.filamat" "${PROJECT_BINARY_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${output}/arena_floor.filamat" "${PROJECT_BINARY_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${output}/toon.filamat" "${PROJECT_BINARY_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${output}/toon_alpha.filamat" "${PROJECT_BINARY_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${output}/toon_mask.filamat" "${PROJECT_BINARY_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${output}/vfx_unlit.filamat" "${PROJECT_BINARY_DIR}"
        DEPENDS "${output}/toon_mask.filamat" "${output}/vfx_unlit.filamat" "${output}/hud_overlay.filamat" "${output}/arena_floor.filamat"
            "${output}/toon.filamat" "${output}/toon_alpha.filamat"
        VERBATIM)
    add_dependencies(waterengine_runner waterengine_runner_desktop_assets)
    if(BUILD_TESTING)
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
    add_test(NAME runner.desktop COMMAND waterengine_runner
            --game "${WATERENGINE_ROOT}/templates/lua-game" --desktop-smoke)
        set_tests_properties(runner.desktop PROPERTIES
            PASS_REGULAR_EXPRESSION "WATERENGINE_GRAPHICS_OK id=my_lua_game frames=3"
            TIMEOUT 20)
    endif()
endif()
