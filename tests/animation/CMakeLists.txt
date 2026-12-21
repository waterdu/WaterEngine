cmake_minimum_required(VERSION 3.20)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(WaterEngineAnimationTests LANGUAGES CXX)
    enable_testing()

    add_executable(animation_test local_sampler_test.cpp ../../src/animation/local_sampler.cpp)
    target_include_directories(animation_test PRIVATE ../../include)

    add_executable(skeleton_test skeleton_test.cpp
        ../../src/animation/skeleton.cpp ../../src/animation/local_sampler.cpp)
    target_include_directories(skeleton_test PRIVATE ../../include)

    add_executable(pose_blend_test pose_blend_test.cpp ../../src/animation/pose_blend.cpp)
    target_include_directories(pose_blend_test PRIVATE ../../include)

    add_executable(skinning_test skinning_test.cpp
        ../../src/animation/skinning.cpp
        ../../src/animation/skeleton.cpp
        ../../src/animation/local_sampler.cpp)
    target_include_directories(skinning_test PRIVATE ../../include)

    add_executable(glb_clip_test glb_clip_test.cpp
        ../../src/animation/glb_clip.cpp
        ../../src/animation/skinning.cpp
        ../../src/animation/skeleton.cpp
        ../../src/animation/local_sampler.cpp)
    target_include_directories(glb_clip_test PRIVATE ../../include)

    add_executable(anim_player_test anim_player_test.cpp
        ../../src/animation/glb_clip.cpp
        ../../src/animation/anim_player.cpp
        ../../src/animation/pose_blend.cpp
        ../../src/animation/skinning.cpp
        ../../src/animation/skeleton.cpp
        ../../src/animation/local_sampler.cpp)
    target_include_directories(anim_player_test PRIVATE ../../include)

    add_executable(spring_bone_test spring_bone_test.cpp
        ../../src/animation/spring_bone.cpp)
    target_include_directories(spring_bone_test PRIVATE ../../include)
else()
    add_executable(animation_test local_sampler_test.cpp)
    target_link_libraries(animation_test PRIVATE waterengine_core)

    add_executable(skeleton_test skeleton_test.cpp)
    target_link_libraries(skeleton_test PRIVATE waterengine_core)

    add_executable(pose_blend_test pose_blend_test.cpp)
    target_link_libraries(pose_blend_test PRIVATE waterengine_core)

    add_executable(skinning_test skinning_test.cpp)
    target_link_libraries(skinning_test PRIVATE waterengine_core)

    add_executable(glb_clip_test glb_clip_test.cpp)
    target_link_libraries(glb_clip_test PRIVATE waterengine_core)

    add_executable(anim_player_test anim_player_test.cpp)
    target_link_libraries(anim_player_test PRIVATE waterengine_core)

    add_executable(scene_lod_test scene_lod_test.cpp)
    target_link_libraries(scene_lod_test PRIVATE waterengine_core)
    add_test(NAME animation.scene_lod COMMAND scene_lod_test)
    add_executable(contact_pose_test contact_pose_test.cpp)
    target_link_libraries(contact_pose_test PRIVATE waterengine_core)
    add_test(NAME animation.contact_pose COMMAND contact_pose_test)

    add_executable(character_stage_test character_stage_test.cpp)
    target_link_libraries(character_stage_test PRIVATE waterengine_core)
    add_test(NAME animation.character_stage COMMAND character_stage_test)

    add_executable(spring_bone_test spring_bone_test.cpp)
    target_link_libraries(spring_bone_test PRIVATE waterengine_core)
endif()
target_compile_features(animation_test PRIVATE cxx_std_20)
set_target_properties(animation_test PROPERTIES CXX_EXTENSIONS OFF)
foreach(suite IN ITEMS tracks playback rotation invalid allocations)
    add_test(NAME animation.${suite} COMMAND animation_test ${suite})
endforeach()

target_compile_features(skeleton_test PRIVATE cxx_std_20)
set_target_properties(skeleton_test PROPERTIES CXX_EXTENSIONS OFF)
foreach(suite IN ITEMS hierarchy affine sampling invalid deep allocations)
    add_test(NAME animation.skeleton.${suite} COMMAND skeleton_test ${suite})
endforeach()

target_compile_features(pose_blend_test PRIVATE cxx_std_20)
set_target_properties(pose_blend_test PROPERTIES CXX_EXTENSIONS OFF)
foreach(suite IN ITEMS basic rotation weights invalid allocations)
    add_test(NAME animation.pose_blend.${suite} COMMAND pose_blend_test ${suite})
endforeach()

target_compile_features(skinning_test PRIVATE cxx_std_20)
set_target_properties(skinning_test PROPERTIES CXX_EXTENSIONS OFF)
foreach(suite IN ITEMS basic joint_map col_major invalid allocations)
    add_test(NAME animation.skinning.${suite} COMMAND skinning_test ${suite})
endforeach()

target_compile_features(glb_clip_test PRIVATE cxx_std_20)
set_target_properties(glb_clip_test PROPERTIES CXX_EXTENSIONS OFF)
foreach(suite IN ITEMS valid_pipeline edge_features malformed_negatives)
    add_test(NAME animation.glb_clip.${suite} COMMAND glb_clip_test ${suite})
endforeach()

target_compile_features(anim_player_test PRIVATE cxx_std_20)
set_target_properties(anim_player_test PROPERTIES CXX_EXTENSIONS OFF)
foreach(suite IN ITEMS basic blend invalid allocations)
    add_test(NAME animation.anim_player.${suite} COMMAND anim_player_test ${suite})
endforeach()

target_compile_features(spring_bone_test PRIVATE cxx_std_20)
set_target_properties(spring_bone_test PROPERTIES CXX_EXTENSIONS OFF)
if(MSVC)
    target_compile_options(spring_bone_test PRIVATE /W4 /WX /permissive-)
endif()
foreach(suite IN ITEMS rest_and_gravity external_force_and_cone colliders
                       teleport_and_reset reproducibility invalid allocations)
    add_test(NAME animation.spring_bone.${suite} COMMAND spring_bone_test ${suite})
endforeach()
