#include "waterengine/camera_projection.hpp"

#include <cmath>
#include <iostream>
#include <string_view>

namespace cp = waterengine::camera_projection;

namespace {
int failures = 0;
void check(bool ok, std::string_view label) {
    if (!ok) {
        std::cerr << "FAIL: " << label << '\n';
        ++failures;
    }
}
bool near(double a, double b, double eps = 1e-6) { return std::abs(a - b) <= eps; }
}

int main() {
    const auto built = cp::make_basis({0, 0, 0}, {0, 0, -1}, 90.0);
    check(built.basis.has_value(), "basis builds");
    if (!built.basis) return 1;
    const auto& b = *built.basis;
    check(near(b.forward.z, -1) && near(b.right.x, 1) && near(b.up.y, 1), "look-at basis axes");

    cp::Error err = cp::Error::invalid_point;
    const auto center = cp::world_to_view(b, {0, 0, -1}, &err);
    check(center && err == cp::Error::none, "center projects");
    if (center) {
        check(near(center->x, 640) && near(center->y, 360) && near(center->depth, 1) && center->visible,
              "center is design canvas center");
    }
    const auto side = cp::world_to_view(b, {1, 0, -1});
    check(side && near(side->x, 1000) && near(side->y, 360), "right side maps to +x");
    const auto below = cp::world_to_view(b, {0, -1, -1});
    check(below && near(below->x, 640) && near(below->y, 720), "below maps to +y screen");
    const auto behind = cp::world_to_view(b, {0, 0, 1});
    check(behind && !behind->visible && std::isfinite(behind->x), "behind keeps finite data but invisible");
    check(!cp::world_to_view(b, {std::nan(""), 0, 0}, &err) && err == cp::Error::invalid_point,
          "non-finite point rejected");

    const auto ray = cp::screen_ray(b, 0.5, 0.5, 16.0 / 9.0);
    check(ray && near(ray->direction.x, 0) && near(ray->direction.y, 0) && near(ray->direction.z, -1),
          "center ray looks forward");
    const auto corner = cp::screen_ray(b, 0.0, 0.0, 16.0 / 9.0);
    check(corner && corner->direction.x < 0 && corner->direction.y > 0 && corner->direction.z < 0,
          "top-left ray points left/up");
    if (corner) {
        const double len = std::sqrt(corner->direction.x * corner->direction.x +
            corner->direction.y * corner->direction.y + corner->direction.z * corner->direction.z);
        check(near(len, 1.0), "ray is normalized");
    }
    check(!cp::screen_ray(b, -0.1, 0.5, 1.0, &err) && err == cp::Error::invalid_view_point,
          "out-of-range view x rejected");
    check(!cp::screen_ray(b, 0.5, 0.5, 0.0, &err) && err == cp::Error::invalid_aspect,
          "non-positive aspect rejected");

    // Looking from (0,2,0) toward (0,0,-2): the center ray hits y=0 at z=-2.
    const auto down = cp::make_basis({0, 2, 0}, {0, 0, -2}, 90.0);
    check(down.basis.has_value(), "down basis builds");
    if (down.basis) {
        const auto hit = cp::view_to_plane(*down.basis, 0.5, 0.5, 16.0 / 9.0, 0.0, &err);
        check(hit && err == cp::Error::none, "center ray hits plane");
        if (hit) {
            check(near(hit->x, 0) && near(hit->z, -2) && near(hit->y, 0) &&
                  near(hit->depth, std::sqrt(8.0)), "plane hit position and depth");
        }
        check(!cp::view_to_plane(*down.basis, 0.5, 0.5, 16.0 / 9.0, 10.0, &err) &&
              err == cp::Error::behind_camera, "plane behind camera rejected");
    }
    const auto horizontal = cp::make_basis({0, 2, 0}, {0, 2, -1}, 90.0);
    check(horizontal.basis.has_value(), "horizontal basis builds");
    if (horizontal.basis) {
        check(!cp::view_to_plane(*horizontal.basis, 0.5, 0.5, 16.0 / 9.0, 0.0, &err) &&
              err == cp::Error::parallel_to_plane, "parallel ray rejected");
    }

    check(!cp::make_basis({0, 0, 0}, {0, 0, 0}, 60).basis, "degenerate lens rejected");
    check(cp::make_basis({0, 0, 0}, {0, 0, -1}, 0).error == cp::Error::invalid_lens, "fov bounds");
    check(!cp::make_basis({0, 0, 0}, {0, 0, -1}, 60, 0).basis, "near must be positive");
    check(cp::make_basis({0, 0, 0}, {0, 0, -1}, 60).basis.has_value(), "default near builds");

    if (failures) {
        std::cerr << failures << " camera projection checks failed\n";
        return 1;
    }
    std::cout << "CAMERA_PROJECTION_OK\n";
    return 0;
}