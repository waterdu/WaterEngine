cmake_minimum_required(VERSION 3.20)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(WaterEngineGeometryTests LANGUAGES CXX)
    enable_testing()

    add_executable(geometry_test overlap_test.cpp ../../src/geometry/overlap.cpp)
    target_include_directories(geometry_test PRIVATE ../../include)

    add_executable(segment_test segment_test.cpp ../../src/geometry/segment.cpp)
    target_include_directories(segment_test PRIVATE ../../include)

    add_executable(segment_cast_test segment_cast_test.cpp
        ../../src/geometry/segment_cast.cpp
        ../../src/geometry/segment.cpp)
    target_include_directories(segment_cast_test PRIVATE ../../include)

    add_executable(capsule_test capsule_test.cpp
        ../../src/geometry/capsule.cpp
        ../../src/geometry/overlap.cpp)
    target_include_directories(capsule_test PRIVATE ../../include)

    add_executable(hit_volume_test hit_volume_test.cpp
        ../../src/geometry/hit_volume.cpp
        ../../src/geometry/capsule.cpp
        ../../src/geometry/overlap.cpp)
    target_include_directories(hit_volume_test PRIVATE ../../include)
else()
    add_executable(geometry_test overlap_test.cpp)
    target_link_libraries(geometry_test PRIVATE waterengine_core)

    add_executable(segment_test segment_test.cpp)
    target_link_libraries(segment_test PRIVATE waterengine_core)

    add_executable(segment_cast_test segment_cast_test.cpp)
    target_link_libraries(segment_cast_test PRIVATE waterengine_core)

    add_executable(capsule_test capsule_test.cpp)
    target_link_libraries(capsule_test PRIVATE waterengine_core)

    add_executable(hit_volume_test hit_volume_test.cpp)
    target_link_libraries(hit_volume_test PRIVATE waterengine_core)
endif()
target_compile_features(geometry_test PRIVATE cxx_std_20)
set_target_properties(geometry_test PROPERTIES CXX_EXTENSIONS OFF)
if(MSVC)
    target_compile_options(geometry_test PRIVATE /W4 /WX /permissive-)
endif()
foreach(suite IN ITEMS spheres sphere_box boxes invalid extremes properties)
    add_test(NAME geometry.${suite} COMMAND geometry_test ${suite})
endforeach()

target_compile_features(segment_test PRIVATE cxx_std_20)
set_target_properties(segment_test PROPERTIES CXX_EXTENSIONS OFF)
if(MSVC)
    target_compile_options(segment_test PRIVATE /W4 /WX /permissive-)
endif()
foreach(suite IN ITEMS basic tangent degenerate parallel_and_point invalid extremes properties)
    add_test(NAME geometry.segment.${suite} COMMAND segment_test ${suite})
endforeach()

target_compile_features(segment_cast_test PRIVATE cxx_std_20)
set_target_properties(segment_cast_test PROPERTIES CXX_EXTENSIONS OFF)
if(MSVC)
    target_compile_options(segment_cast_test PRIVATE /W4 /WX /permissive-)
endif()
foreach(suite IN ITEMS basic tangent_and_degenerate invalid_and_extremes sorting properties)
    add_test(NAME geometry.segment_cast.${suite} COMMAND segment_cast_test ${suite})
endforeach()

target_compile_features(capsule_test PRIVATE cxx_std_20)
set_target_properties(capsule_test PROPERTIES CXX_EXTENSIONS OFF)
if(MSVC)
    target_compile_options(capsule_test PRIVATE /W4 /WX /permissive-)
endif()
foreach(suite IN ITEMS basic_and_tangent degenerate invalid_and_extremes properties
                       segment_sphere capsule_capsule capsule_extremes capsule_properties)
    add_test(NAME geometry.capsule.${suite} COMMAND capsule_test ${suite})
endforeach()

target_compile_features(hit_volume_test PRIVATE cxx_std_20)
set_target_properties(hit_volume_test PROPERTIES CXX_EXTENSIONS OFF)
if(MSVC)
    target_compile_options(hit_volume_test PRIVATE /W4 /WX /permissive-)
endif()
foreach(suite IN ITEMS transforms sphere_obb sphere_hull capsule_and_obb rig_query
                       invalid_and_buffers allocations)
    add_test(NAME geometry.hit_volume.${suite} COMMAND hit_volume_test ${suite})
endforeach()
