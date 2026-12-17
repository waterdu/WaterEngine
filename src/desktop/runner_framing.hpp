#pragma once

#include <math/vec3.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace desktop::runner_framing {

struct Envelope {
    filament::math::double3 feet;
    double half_width, half_depth, height; // World-space, axis-aligned; the box starts at feet.y.
};

struct Input {
    filament::math::double3 focus;
    double vertical_fov_degrees, aspect, min_boom, max_boom, room, side, rise;
    double horizontal_margin, vertical_margin; // Fraction of each half-viewport reserved at its edge.
};

struct Shot {
    filament::math::double3 eye;
    double boom, vertical_fov_degrees;
    bool fits;
};

// Boom is Z retreat from focus; room is the hard limit and may override min_boom.
// side selects +Z or -Z; rise is the vertical climb per unit of Z retreat.
// Test against lookAt(eye, focus, {0,1,0}) with the desktop near plane of 0.05.
// Keep the authored lens if possible; only widen it when retreat runs out.
inline Shot fit(const Input& in, const std::array<Envelope, 2>& actors) {
    constexpr double max_fov = 87.0;
    constexpr double radians_half = std::numbers::pi / 360.0;
    constexpr double near_depth = 0.05 + 1e-6;
    const auto finite = [](double v) { return std::isfinite(v); };
    const auto finite_point = [&](const filament::math::double3& p) {
        return finite(p.x) && finite(p.y) && finite(p.z);
    };
    const auto focus = finite_point(in.focus) ? in.focus : filament::math::double3{};
    const double fov = finite(in.vertical_fov_degrees)
        ? std::clamp(in.vertical_fov_degrees, 1.0, max_fov) : 52.0;
    const double side = in.side < 0.0 ? -1.0 : 1.0;
    const double rise = finite(in.rise) ? in.rise : 0.0;
    const double cap = finite(in.room) && finite(in.max_boom)
        ? std::max(0.0, std::min(in.room, in.max_boom)) : 0.0;
    const auto shot = [&](double boom, double lens, bool fits) -> Shot {
        if (!(boom > 0.0)) { // No legal retreat. Keep lookAt nondegenerate without crossing the wall.
            return {focus + filament::math::double3{0.05, 0.05, 0.0}, 0.0, lens, false};
        }
        const auto eye = focus + filament::math::double3{0.0, rise * boom, side * boom};
        if (!finite_point(eye) || eye.z == focus.z) {
            return {focus + filament::math::double3{0.05, 0.05, 0.0}, 0.0, lens, false};
        }
        return {eye, boom, lens, fits};
    };
    if (!(cap > 0.0) || !finite_point(in.focus) || !finite(in.min_boom) ||
        !finite(in.side) || !finite(in.rise) || !finite(in.aspect) || !(in.aspect > 0.0) ||
        !finite(in.horizontal_margin) || in.horizontal_margin < 0.0 || in.horizontal_margin >= 1.0 ||
        !finite(in.vertical_margin) || in.vertical_margin < 0.0 || in.vertical_margin >= 1.0) {
        return shot(cap, fov, false);
    }

    const double axis = std::hypot(1.0, rise);
    const double c = 1.0 / axis;
    const double s = rise / axis;
    const double x_scale = in.aspect * (1.0 - in.horizontal_margin);
    const double y_scale = 1.0 - in.vertical_margin;
    const double tangent = std::tan(fov * radians_half);
    const double max_tangent = std::tan(max_fov * radians_half);

    double required_boom = std::clamp(in.min_boom, 0.0, cap);
    double required_tangent_at_cap = tangent;
    bool cap_has_near_clearance = true;
    for (const auto& a : actors) {
        if (!finite_point(a.feet) || !finite(a.half_width) || !finite(a.half_depth) ||
            !finite(a.height) || a.half_width < 0.0 || a.half_depth < 0.0 || a.height < 0.0) {
            return shot(cap, fov, false);
        }
        for (const double wx : {-a.half_width, a.half_width}) {
            for (const double wy : {0.0, a.height}) {
                for (const double wz : {-a.half_depth, a.half_depth}) {
                    const double x = (a.feet.x - focus.x) + wx;
                    const double y = (a.feet.y - focus.y) + wy;
                    const double z = side * ((a.feet.z - focus.z) + wz);
                    const double up = c * y - s * z;
                    const double depth_offset = -s * y - c * z;
                    const double cone = std::max(std::abs(x) / x_scale, std::abs(up) / y_scale);
                    if (!finite(cone) || !finite(depth_offset)) return shot(cap, fov, false);
                    // The direction to focus is fixed, so depth grows linearly with boom.
                    // Frustum half spaces are convex: the eight corners enclose the whole box.
                    required_boom = std::max(required_boom,
                        (std::max(near_depth, cone / tangent) - depth_offset) / axis);
                    const double cap_depth = std::fma(cap, axis, depth_offset);
                    if (!(cap_depth >= near_depth)) cap_has_near_clearance = false;
                    else required_tangent_at_cap = std::max(required_tangent_at_cap, cone / cap_depth);
                }
            }
        }
    }
    if (required_boom <= cap) {
        const double boom = std::max(required_boom, std::min(cap, 1e-6));
        return shot(std::min(cap, std::nextafter(boom, cap)), fov, true);
    }
    if (!cap_has_near_clearance || required_tangent_at_cap > max_tangent) {
        return shot(cap, max_fov, false);
    }
    const double widened = std::atan(required_tangent_at_cap) / radians_half;
    return shot(cap, std::clamp(std::nextafter(widened, max_fov), fov, max_fov), true);
}

} // namespace desktop::runner_framing

