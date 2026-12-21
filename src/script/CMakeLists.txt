set(lua_dir "${WATERENGINE_ROOT}/build/deps/lua-5.4.9/src")
if(NOT EXISTS "${lua_dir}/lua.h")
    message(FATAL_ERROR "Missing Lua 5.4.9 source in build/deps/lua-5.4.9/src. See THIRD_PARTY_NOTICES.md.")
endif()

set(LUA54_SOURCES
    "${lua_dir}/lapi.c"
    "${lua_dir}/lauxlib.c"
    "${lua_dir}/lbaselib.c"
    "${lua_dir}/lcode.c"
    "${lua_dir}/lcorolib.c"
    "${lua_dir}/lctype.c"
    "${lua_dir}/ldblib.c"
    "${lua_dir}/ldebug.c"
    "${lua_dir}/ldo.c"
    "${lua_dir}/ldump.c"
    "${lua_dir}/lfunc.c"
    "${lua_dir}/lgc.c"
    "${lua_dir}/linit.c"
    "${lua_dir}/liolib.c"
    "${lua_dir}/llex.c"
    "${lua_dir}/lmathlib.c"
    "${lua_dir}/lmem.c"
    "${lua_dir}/loadlib.c"
    "${lua_dir}/lobject.c"
    "${lua_dir}/lopcodes.c"
    "${lua_dir}/loslib.c"
    "${lua_dir}/lparser.c"
    "${lua_dir}/lstate.c"
    "${lua_dir}/lstring.c"
    "${lua_dir}/lstrlib.c"
    "${lua_dir}/ltable.c"
    "${lua_dir}/ltablib.c"
    "${lua_dir}/ltm.c"
    "${lua_dir}/lundump.c"
    "${lua_dir}/lutf8lib.c"
    "${lua_dir}/lvm.c"
    "${lua_dir}/lzio.c"
)

add_library(lua54 STATIC ${LUA54_SOURCES})
target_include_directories(lua54 PUBLIC "${lua_dir}")
if(MSVC)
    target_compile_definitions(lua54 PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
if(UNIX AND NOT APPLE)
    target_link_libraries(lua54 PUBLIC m)
endif()

add_library(waterengine_script STATIC lua_host.cpp script_runtime.cpp json_ref_resolver.cpp)
target_compile_features(waterengine_script PUBLIC cxx_std_20)
target_include_directories(waterengine_script PUBLIC "${WATERENGINE_ROOT}/include")
target_link_libraries(waterengine_script PUBLIC waterengine_core PRIVATE lua54)

add_executable(waterengine_script_sample sample_main.cpp)
target_link_libraries(waterengine_script_sample PRIVATE waterengine_script)
set_target_properties(waterengine_script_sample PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")

if(NOT CMAKE_CROSSCOMPILING)
    add_executable(luac "${lua_dir}/luac.c")
    target_link_libraries(luac PRIVATE lua54)
    if(MSVC)
        target_compile_definitions(luac PRIVATE _CRT_SECURE_NO_WARNINGS)
    endif()
    set_target_properties(luac PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
endif()

if(BUILD_TESTING AND CMAKE_SOURCE_DIR STREQUAL WATERENGINE_ROOT)
    add_executable(lua_host_test "${WATERENGINE_ROOT}/tests/lua_host_test.cpp")
    target_link_libraries(lua_host_test PRIVATE waterengine_script)
    set_target_properties(lua_host_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
    add_test(NAME script.lua_host COMMAND lua_host_test "${WATERENGINE_ROOT}/tests/lua_samples/guide_readonly_sample.lua")
    add_executable(runner_menu_test "${WATERENGINE_ROOT}/tests/runner_menu_test.cpp")
    target_link_libraries(runner_menu_test PRIVATE waterengine_script)
    set_target_properties(runner_menu_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
    add_test(NAME script.runner_menu COMMAND runner_menu_test)
    add_executable(scene_models_lua_test "${WATERENGINE_ROOT}/tests/scene_models_lua_test.cpp")
    target_link_libraries(scene_models_lua_test PRIVATE waterengine_script)
    set_target_properties(scene_models_lua_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
    add_test(NAME script.scene_models COMMAND scene_models_lua_test "${WATERENGINE_ROOT}/tests/lua_samples/scene_model_cues.lua")
    add_executable(camera_projection_lua_test "${WATERENGINE_ROOT}/tests/camera_projection_lua_test.cpp")
    target_link_libraries(camera_projection_lua_test PRIVATE waterengine_script)
    set_target_properties(camera_projection_lua_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
    add_test(NAME script.camera_projection COMMAND camera_projection_lua_test "${WATERENGINE_ROOT}/tests/lua_samples/camera_projection.lua")
    add_executable(ui_primitives_lua_test "${WATERENGINE_ROOT}/tests/ui_primitives_lua_test.cpp")
    target_link_libraries(ui_primitives_lua_test PRIVATE waterengine_script)
    set_target_properties(ui_primitives_lua_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
    add_test(NAME script.ui_primitives COMMAND ui_primitives_lua_test "${WATERENGINE_ROOT}/tests/lua_samples/ui_primitives.lua")
    add_executable(screenshot_lua_test "${WATERENGINE_ROOT}/tests/screenshot_lua_test.cpp")
    target_link_libraries(screenshot_lua_test PRIVATE waterengine_script)
    set_target_properties(screenshot_lua_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
    add_test(NAME script.screenshot_request COMMAND screenshot_lua_test "${WATERENGINE_ROOT}/tests/lua_samples/screenshot_request.lua")
    add_executable(walker_lua_test "${WATERENGINE_ROOT}/tests/walker_lua_test.cpp")
    target_link_libraries(walker_lua_test PRIVATE waterengine_script)
    set_target_properties(walker_lua_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
    add_test(NAME script.walker COMMAND walker_lua_test "${WATERENGINE_ROOT}/tests/lua_samples/walker.lua")
    add_executable(level_objects_lua_test "${WATERENGINE_ROOT}/tests/level_objects_lua_test.cpp")
    target_link_libraries(level_objects_lua_test PRIVATE waterengine_script)
    set_target_properties(level_objects_lua_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
    add_test(NAME script.level_objects COMMAND level_objects_lua_test "${WATERENGINE_ROOT}/tests/lua_samples/level_objects.lua" "${WATERENGINE_ROOT}/tests/fixtures")
    add_executable(first_person_lua_test "${WATERENGINE_ROOT}/tests/first_person_lua_test.cpp")
    target_link_libraries(first_person_lua_test PRIVATE waterengine_script)
    set_target_properties(first_person_lua_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
    add_test(NAME script.first_person COMMAND first_person_lua_test "${WATERENGINE_ROOT}/tests/lua_samples/first_person.lua")
    add_executable(text_texture_lua_test "${WATERENGINE_ROOT}/tests/text_texture_lua_test.cpp")
    target_link_libraries(text_texture_lua_test PRIVATE waterengine_script)
    set_target_properties(text_texture_lua_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
    add_test(NAME script.text_texture COMMAND text_texture_lua_test "${WATERENGINE_ROOT}/tests/lua_samples/text_texture.lua" "${WATERENGINE_ROOT}/tests/fixtures")
    add_executable(flow_ribbon_test "${WATERENGINE_ROOT}/tests/flow_ribbon_test.cpp")
    target_link_libraries(flow_ribbon_test PRIVATE waterengine_script)
    add_test(NAME script.flow_ribbon COMMAND flow_ribbon_test "${WATERENGINE_ROOT}/tests/lua_samples/flow_ribbon.lua")
    add_executable(ui_surface_lua_test "${WATERENGINE_ROOT}/tests/ui_surface_lua_test.cpp")
    target_link_libraries(ui_surface_lua_test PRIVATE waterengine_script)
    add_test(NAME script.ui_surface COMMAND ui_surface_lua_test "${WATERENGINE_ROOT}/tests/lua_samples/surface_ui_flow.lua")
endif()

# Generic script bootstrap: game projects are not CMake subprojects.
if(NOT CMAKE_CROSSCOMPILING AND CMAKE_SOURCE_DIR STREQUAL WATERENGINE_ROOT)
    add_executable(waterengine_runner game_runner.cpp native_match.cpp content_recipe.cpp)
    target_link_libraries(waterengine_runner PRIVATE waterengine_script lua54)
    if(MSVC)
        target_link_options(waterengine_runner PRIVATE /Brepro)
    endif()
    set_target_properties(waterengine_runner PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
    if(BUILD_TESTING)
        add_executable(content_recipe_test "${WATERENGINE_ROOT}/tests/content_recipe_test.cpp" content_recipe.cpp)
        target_link_libraries(content_recipe_test PRIVATE waterengine_core lua54)
        add_test(NAME runner.content_recipe COMMAND content_recipe_test)
        add_test(NAME runner.author_ui_preview COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
            "-DPROJECT=${WATERENGINE_ROOT}/templates/lua-game/examples/ui_preview"
            "-DWORK=${PROJECT_BINARY_DIR}/author-ui-test"
            -P "${WATERENGINE_ROOT}/tests/author_ui_preview.cmake")
        add_test(NAME runner.flow_ribbon_json COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>" "-DDEMO=${WATERENGINE_ROOT}/templates/flow-ribbon"
            "-DWORK=${PROJECT_BINARY_DIR}/flow-ribbon-contract" -P "${WATERENGINE_ROOT}/tests/flow_ribbon_json.cmake")
        add_test(NAME runner.capture_stride_contract COMMAND "${CMAKE_COMMAND}"
            "-DRUNNER=$<TARGET_FILE:waterengine_runner>" "-DGAME=${WATERENGINE_ROOT}/templates/flow-ribbon"
            -P "${WATERENGINE_ROOT}/tests/capture_stride_contract.cmake")
        foreach(case starter standalone script_paths traversal schema syntax duplicate module_id project_dll headless_flow_cues action_effects audio_bank_capacity json_refs)
            add_test(NAME runner.${case} COMMAND "${CMAKE_COMMAND}"
                "-DRUNNER=$<TARGET_FILE:waterengine_runner>"
                "-DTEMPLATE_DIR=${WATERENGINE_ROOT}/templates/lua-game"
                "-DFIXTURE=${PROJECT_BINARY_DIR}/runner-tests/project ${case}"
                "-DCASE=${case}"
                -P "${WATERENGINE_ROOT}/tests/game_runner.cmake")
        endforeach()
    endif()
endif()

if(ANDROID)
    add_library(waterengine_project SHARED game_runner.cpp native_match.cpp content_recipe.cpp android_window.cpp)
    target_link_libraries(waterengine_project PRIVATE waterengine_script lua54 log dl)
    set_target_properties(waterengine_project PROPERTIES
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/android-package")
endif()
