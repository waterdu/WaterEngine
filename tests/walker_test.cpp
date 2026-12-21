#include "waterengine/walker.hpp"

#include <cmath>
#include <iostream>
#include <string_view>

using waterengine::Walker;
using waterengine::WalkerBox;
using waterengine::WalkerConfig;
using waterengine::WalkerInput;
using waterengine::WalkerHeightfield;
using waterengine::WalkerMesh;
using waterengine::WalkerRamp;
using waterengine::WalkerState;

namespace {
int failures = 0;
void check(bool ok, std::string_view label) {
    if (!ok) { std::cerr << "FAIL: " << label << '\n'; ++failures; }
}
bool near(double a, double b, double eps = 1e-4) { return std::abs(a - b) <= eps; }
}

int main() {
    WalkerConfig cfg;
    cfg.speed = 6.0;
    cfg.jump_speed = 6.0;
    cfg.gravity = 20.0;

    // Flat ground: one second forward covers speed * 1s, eye follows feet.
    Walker walker(cfg);
    WalkerInput input;
    input.forward = 1.0;
    walker.set_input(input);
    auto state = walker.step(60);
    check(near(state.x, 0.0) && near(state.z, -6.0, 1e-3) && state.grounded, "flat forward one second");
    check(near(state.eye_y, cfg.eye_height) && near(state.eye_z, state.z), "eye follows feet");

    // Look and pitch clamp; zero look delta is consumed after one tick.
    WalkerInput look;
    look.look_dx_deg = 90.0;
    look.look_dy_deg = 500.0;
    walker.set_input(look);
    state = walker.step(1);
    check(near(state.yaw_deg, 90.0) && near(state.pitch_deg, 85.0), "look applied and pitch clamped");
    state = walker.step(1);
    check(near(state.yaw_deg, 90.0), "look delta does not persist");

    // Wall stops and strafe slides along X without penetration.
    Walker wall_walker(cfg);
    check(wall_walker.add_box({-1.0, 0.0, -3.0, 1.0, 3.0, -2.8}), "wall added");
    WalkerInput forward;
    forward.forward = 1.0;
    wall_walker.set_input(forward);
    state = wall_walker.step(120);
    check(state.z <= -2.8 + cfg.radius + 1e-3 && state.z >= -2.8 + cfg.radius - 0.05,
          "wall clamps at radius");
    check(near(state.x, 0.0, 1e-3), "no lateral drift against flat wall");

    Walker slide_walker(cfg);
    slide_walker.add_box({-1.0, 0.0, -3.0, 1.0, 3.0, -2.8});
    WalkerInput diag;
    diag.forward = 1.0;
    diag.strafe = 1.0;
    slide_walker.set_input(diag);
    state = slide_walker.step(120);
    check(state.x > 2.0, "diagonal input slides along wall on X");
    check(state.z <= -2.8 + cfg.radius + 1e-3, "slide keeps Z out of wall");

    // Low box is stepped up; tall box blocks at same height gain.
    Walker step_walker(cfg);
    check(step_walker.add_box({-1.0, 0.0, -2.5, 1.0, 0.22, -1.5}), "low box added");
    WalkerInput fwd;
    fwd.forward = 1.0;
    step_walker.set_input(fwd);
    state = step_walker.step(20);
    check(near(state.y, 0.22) && state.grounded, "max_step climbs low box");

    Walker block_walker(cfg);
    check(block_walker.add_box({-1.0, 0.0, -2.5, 1.0, 0.60, -1.5}), "tall box added");
    block_walker.set_input(fwd);
    state = block_walker.step(60);
    check(near(state.y, 0.0) && state.z > -2.5 + cfg.radius - 0.05, "tall box blocks instead of climbing");

    // Ramp 1m rise over 4m run is walkable; steep 2m over 1m is not.
    WalkerConfig uphill;
    uphill.speed = 6.0;
    WalkerState uphill_start;
    uphill_start.z = -3.0;
    uphill_start.yaw_deg = 180.0; // yaw 180 looks toward +Z
    WalkerInput ramp_in;
    ramp_in.forward = 1.0;
    Walker ramp_walker(uphill, uphill_start);
    check(ramp_walker.add_ramp({-2.0, -2.0, 2.0, 2.0, 0.0, 1.0, true}), "ramp added");
    ramp_walker.set_input(ramp_in);
    state = ramp_walker.step(30); // z=0, midpoint of the 4 m ramp -> y=0.5
    check(near(state.z, 0.0, 1e-3) && near(state.y, 0.5, 0.02) && state.grounded,
          "ramp height follows forward position");

    Walker steep_walker(uphill, uphill_start);
    check(steep_walker.add_ramp({-2.0, -2.0, 2.0, -1.0, 0.0, 2.0, true}), "steep ramp added");
    steep_walker.set_input(ramp_in);
    state = steep_walker.step(20);
    check(state.y < 0.05, "slope beyond max_slope_deg does not lift walker");

    // Heightfield: gentle +Z slope is walkable and interpolated.
    WalkerConfig height_cfg;
    height_cfg.speed = 6.0;
    WalkerState height_start;
    height_start.x = 0.0; height_start.z = -1.0; height_start.y = 0.0; height_start.yaw_deg = 180.0;
    Walker height_walker(height_cfg, height_start);
    WalkerHeightfield field;
    field.origin_x = -1.0; field.origin_z = -1.0; field.cell_size = 1.0;
    field.width = 3; field.height = 3;
    field.heights = {0,0,0, 0.5,0.5,0.5, 1,1,1};
    check(height_walker.add_heightfield(field), "heightfield added");
    WalkerInput height_in; height_in.forward = 1.0;
    height_walker.set_input(height_in);
    state = height_walker.step(15);
    check(near(state.z, 0.5, 0.02) && near(state.y, 0.75, 0.03) && state.grounded,
          "heightfield bilinear height");
    check(!height_walker.add_heightfield(WalkerHeightfield{}), "invalid heightfield rejected");

    // Heightfield cliff beyond max_slope_deg blocks forward motion.
    WalkerState cliff_start;
    cliff_start.z = -1.0; cliff_start.y = 0.0; cliff_start.yaw_deg = 180.0;
    Walker cliff_walker(height_cfg, cliff_start);
    WalkerHeightfield cliff;
    cliff.origin_x = -1.0; cliff.origin_z = -1.0; cliff.cell_size = 1.0;
    cliff.width = 3; cliff.height = 3;
    cliff.heights = {0,0,0, 2,2,2, 4,4,4};
    check(cliff_walker.add_heightfield(cliff), "steep heightfield added");
    cliff_walker.set_input(height_in);
    state = cliff_walker.step(30);
    check(state.z <= -0.79 && state.y < 0.35, "steep heightfield blocks climb");

    // Jump leaves ground, gravity returns to floor; fixed ticks are deterministic.
    Walker jump_walker(cfg);
    WalkerInput jump;
    jump.jump = true;
    jump_walker.set_input(jump);
    state = jump_walker.step(1);
    check(state.y > 0.0 && !state.grounded, "jump leaves ground");
    state = jump_walker.step(40);
    check(near(state.y, 0.0) && state.grounded, "gravity returns to floor within 41 ticks");
    Walker a(cfg), b(cfg);
    a.set_input(forward);
    b.set_input(forward);
    const auto sa = a.step(180);
    const auto sb = b.step(180);
    check(sa.x == sb.x && sa.y == sb.y && sa.z == sb.z && sa.yaw_deg == sb.yaw_deg,
          "identical inputs are tick-deterministic");

    // Triangle mesh: flat raised floor supports and follows walker.
    Walker mesh_floor(cfg);
    WalkerMesh floor_mesh;
    floor_mesh.vertices = {-10, 0.15, -10, 10, 0.15, -10, 10, 0.15, 10, -10, 0.15, 10};
    floor_mesh.indices = {0, 1, 2, 0, 2, 3};
    check(mesh_floor.add_mesh(floor_mesh), "mesh floor added");
    check(mesh_floor.mesh_count() == 1 && mesh_floor.triangle_count() == 2, "mesh counts");
    check(!mesh_floor.add_mesh(WalkerMesh{}), "empty mesh rejected");
    WalkerMesh bad_index = floor_mesh;
    bad_index.indices[2] = 99;
    check(!mesh_floor.add_mesh(bad_index), "out of range mesh index rejected");
    WalkerMesh bad_vertices = floor_mesh;
    bad_vertices.vertices.pop_back();
    check(!mesh_floor.add_mesh(bad_vertices), "non-xyz vertices rejected");
    state = mesh_floor.step(1);
    check(near(state.y, 0.15, 1e-4) && state.grounded, "mesh floor support snaps to surface");
    mesh_floor.set_input(forward);
    state = mesh_floor.step(60);
    check(near(state.y, 0.15, 1e-4) && near(state.z, -6.0, 1e-3), "walk follows mesh floor");

    // Triangle mesh slope: 1 m rise over 4 m run is walkable and interpolated.
    Walker mesh_ramp_walker(uphill, uphill_start);
    WalkerMesh ramp_mesh;
    ramp_mesh.vertices = {-2, 0, -2, 2, 0, -2, 2, 0.5, 0, -2, 0.5, 0, 2, 1, 2, -2, 1, 2};
    ramp_mesh.indices = {0, 1, 2, 0, 2, 3, 3, 2, 4, 3, 4, 5};
    check(mesh_ramp_walker.add_mesh(ramp_mesh), "mesh ramp added");
    mesh_ramp_walker.set_input(ramp_in);
    state = mesh_ramp_walker.step(30);
    check(near(state.z, 0.0, 2e-3) && near(state.y, 0.5, 0.03) && state.grounded,
          "mesh slope follows forward position");

    // Triangle mesh wall blocks at capsule radius.
    Walker mesh_wall_walker(cfg);
    WalkerMesh wall_mesh;
    wall_mesh.vertices = {-2, 0, -2, 2, 0, -2, 2, 3, -2, -2, 3, -2};
    wall_mesh.indices = {0, 1, 2, 0, 2, 3};
    check(mesh_wall_walker.add_mesh(wall_mesh), "mesh wall added");
    mesh_wall_walker.set_input(forward);
    state = mesh_wall_walker.step(120);
    check(state.z <= -2.0 + cfg.radius + 1e-3 && state.z >= -2.0 + cfg.radius - 0.01,
          "mesh wall clamps at radius");

    // Steep mesh slope blocks climb.
    Walker mesh_steep_walker(uphill, uphill_start);
    WalkerMesh steep_mesh;
    steep_mesh.vertices = {-2, 0, -2, 2, 0, -2, 2, 2, -1, -2, 2, -1};
    steep_mesh.indices = {0, 1, 2, 0, 2, 3};
    check(mesh_steep_walker.add_mesh(steep_mesh), "steep mesh added");
    mesh_steep_walker.set_input(ramp_in);
    state = mesh_steep_walker.step(40);
    check(state.y < 0.2 && state.z < -2.0 + cfg.radius, "steep mesh blocks climb");

    // Dynamic box: enable/disable, move, remove, and invalid handles.
    Walker dynamic_walker(cfg);
    const uint32_t door = dynamic_walker.add_dynamic_box({-1.0, 0.0, -3.0, 1.0, 3.0, -2.8});
    check(door > 0 && dynamic_walker.dynamic_box_count() == 1, "dynamic box added");
    check(dynamic_walker.add_dynamic_box({1, 1, 1, 0, 0, 0}) == 0, "invalid dynamic box rejected");
    check(!dynamic_walker.update_dynamic_box(9999, {-1, 0, -3, 1, 3, -2.8}, true), "unknown dynamic id");
    dynamic_walker.set_input(forward);
    state = dynamic_walker.step(120);
    check(near(state.z, -2.8 + cfg.radius, 1e-2), "dynamic box blocks");
    check(dynamic_walker.update_dynamic_box(door, {-1, 0, -3, 1, 3, -2.8}, false), "dynamic box disabled");
    state = dynamic_walker.step(60);
    check(state.z < -5.5, "disabled dynamic box lets walker pass");
    dynamic_walker.reset({});
    check(dynamic_walker.update_dynamic_box(door, {-1, 0, -2.0, 1, 3, -1.8}, true), "dynamic box moved");
    dynamic_walker.set_input(forward);
    state = dynamic_walker.step(120);
    check(near(state.z, -1.8 + cfg.radius, 1e-2), "moved dynamic box blocks at new place");
    check(dynamic_walker.remove_dynamic_box(door) && dynamic_walker.dynamic_box_count() == 0, "dynamic box removed");
    check(!dynamic_walker.update_dynamic_box(door, {-1, 0, -2, 1, 3, -1.8}, true), "removed dynamic id rejected");
    dynamic_walker.clear_world();
    check(dynamic_walker.mesh_count() == 0 && dynamic_walker.triangle_count() == 0, "clear world clears meshes");

    if (failures) { std::cerr << failures << " walker checks failed\n"; return 1; }
    std::cout << "WALKER_OK\n";
    return 0;
}