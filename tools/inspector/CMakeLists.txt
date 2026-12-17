
cmake_minimum_required(VERSION 3.20)
project(WaterEngineInspector LANGUAGES CXX)
if(NOT WIN32 OR NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "The first inspector uses native Windows x64.")
endif()
get_filename_component(we "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
set(filament "${we}/build/deps/filament-1.81.2" CACHE PATH "Existing Filament SDK")
if(NOT EXISTS "${filament}/include/gltfio/AssetLoader.h")
    message(FATAL_ERROR "Use the same Filament 1.81.2 Windows SDK as WaterEngine.")
endif()
add_executable(waterengine_inspector WIN32 main.cpp model.cpp preview.cpp json_document.cpp json_window.cpp
    "${we}/src/core/strict_json.cpp" "${we}/src/core/atomic_save.cpp")
target_compile_features(waterengine_inspector PRIVATE cxx_std_20)
target_compile_options(waterengine_inspector PRIVATE /utf-8 /W4)
target_compile_definitions(waterengine_inspector PRIVATE NOMINMAX UNICODE _UNICODE)
target_include_directories(waterengine_inspector PRIVATE "${we}/include")
target_include_directories(waterengine_inspector SYSTEM PRIVATE "${filament}/include")
target_link_directories(waterengine_inspector PRIVATE "${filament}/lib/x86_64/md")
target_link_libraries(waterengine_inspector PRIVATE
    gltfio_core uberarchive uberzlib stb ktxreader dracodec basis_transcoder mikktspace meshoptimizer
    filament backend filabridge filaflat utils geometry shaders bluegl bluevk smol-v zstd
    opengl32 gdi32 user32 shlwapi shell32 comctl32 comdlg32)

option(WATERENGINE_INSPECTOR_LIGHTING_TEST "Build the offscreen preview diagnostic" OFF)
if(WATERENGINE_INSPECTOR_LIGHTING_TEST)
    add_executable(inspector_lighting_test lighting_test.cpp preview.cpp)
    foreach(prop COMPILE_FEATURES COMPILE_OPTIONS COMPILE_DEFINITIONS LINK_DIRECTORIES LINK_LIBRARIES)
        get_target_property(value waterengine_inspector ${prop})
        set_target_properties(inspector_lighting_test PROPERTIES ${prop} "${value}")
    endforeach()
    target_include_directories(inspector_lighting_test SYSTEM PRIVATE "${filament}/include")
    target_compile_definitions(inspector_lighting_test PRIVATE INSPECTOR_LIGHTING_TEST)
endif()

# Standalone authoring installation; the player Runner does not include it.
install(TARGETS waterengine_inspector RUNTIME DESTINATION .)
install(FILES
    "../blender/animation_authoring.py"
    "../blender/animation_workspace_entry.py"
    "../blender/export_animation_preview.py"
    "../blender/append_animation_clip.py"
    DESTINATION .)

option(WATERENGINE_INSPECTOR_AUTHOR_TESTS "Build the offline JSON authoring model tests" OFF)
if(WATERENGINE_INSPECTOR_AUTHOR_TESTS)
    enable_testing()
    add_executable(inspector_json_document_test json_document_test.cpp json_document.cpp
        "${we}/src/core/strict_json.cpp" "${we}/src/core/atomic_save.cpp")
    target_compile_features(inspector_json_document_test PRIVATE cxx_std_20)
    target_compile_options(inspector_json_document_test PRIVATE /utf-8 /W4)
    target_compile_definitions(inspector_json_document_test PRIVATE NOMINMAX UNICODE _UNICODE)
    target_include_directories(inspector_json_document_test PRIVATE "${we}/include")
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/json-test-fixture")
    add_test(NAME inspector.json_document COMMAND inspector_json_document_test "${CMAKE_CURRENT_BINARY_DIR}/json-test-fixture")
endif()