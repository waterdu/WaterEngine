cmake_minimum_required(VERSION 3.20)
project(MinimalGame VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(WATERENGINE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../.." CACHE PATH "Path to WaterEngine root")
if(NOT EXISTS "${WATERENGINE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "WaterEngine not found at ${WATERENGINE_DIR}. Pass -DWATERENGINE_DIR=...")
endif()

add_subdirectory("${WATERENGINE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/waterengine")
include(CTest)

add_library(minimal_input STATIC src/input/device_input.cpp)
target_include_directories(minimal_input PUBLIC include)
target_link_libraries(minimal_input PUBLIC waterengine_core)
target_compile_features(minimal_input PUBLIC cxx_std_20)

add_library(minimal_simulation STATIC src/simulation/simulation.cpp)
target_include_directories(minimal_simulation PUBLIC include)
target_link_libraries(minimal_simulation PUBLIC minimal_input)

add_library(minimal_session STATIC src/session/session.cpp)
target_include_directories(minimal_session PUBLIC include)
target_link_libraries(minimal_session PUBLIC minimal_simulation minimal_input)

add_executable(minimal_game src/app/main.cpp)
target_link_libraries(minimal_game PRIVATE minimal_session minimal_simulation minimal_input)

add_executable(minimal_headless src/headless/replay_main.cpp)
target_link_libraries(minimal_headless PRIVATE minimal_session minimal_simulation minimal_input)

if(BUILD_TESTING)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    add_executable(minimal_tests tests/minimal_tests.cpp)
    target_link_libraries(minimal_tests PRIVATE minimal_session minimal_simulation minimal_input)
    foreach(suite IN ITEMS input simulation replay invalid)
        add_test(NAME minimal.${suite} COMMAND minimal_tests ${suite})
    endforeach()
    if(Python3_Interpreter_FOUND)
        add_test(NAME minimal.architecture
            COMMAND "${Python3_EXECUTABLE}" -B
                "${WATERENGINE_DIR}/templates/ai-workflow/scripts/check_architecture.py"
                --project "${CMAKE_CURRENT_SOURCE_DIR}" --verify-negatives)
    endif()
endif()
