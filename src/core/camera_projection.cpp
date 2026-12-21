#include "waterengine/camera_projection.hpp"

#include <algorithm>
#include <cmath>

namespace waterengine::camera_projection {
namespace {

bool finite(double value) noexcept { return std::isfinite(value); }

bool finite_vec(Vec3 value) noexcept {
    return finite(value.x) && finite(value.y) && finite(value.z);
}

void set_error(Error* out, Error value) noexcept {
    if (out) *out = value;
}

} // namespace

const char* error_code(Error error) noexcept {
    switch (error) {
    case Error::none: return "";
    case Error::invalid_lens: return "invalid_lens";
    case Error::degenerate_lens: return "degenerate_lens";
    case Error::invalid_point: return "invalid_point";
    case Error::invalid_view_point: return "invalid_view_point";
    case Error::invalid_aspect: return "invalid_aspect";
    case Error::invalid_plane: return "invalid_plane";
    case Error::parallel_to_plane: return "parallel_to_plane";
    case Error::behind_camera: return "behind_camera";
    }
    return "invalid_argument";
}

BasisResult make_basis(Vec3 eye, Vec3 target, double fov_deg, double near_plane) noexcept {
    if (!finite_vec(eye) || !finite_vec(target) || !finite(fov_deg) ||
        !finite(near_plane) || fov_deg <= 1.0 || fov_deg >= 179.0 || near_plane <= 0.0) {
        return {std::nullopt, Error::invalid_lens};
    }
    double fx = target.x - eye.x;
    double fy = target.y - eye.y;
    double fz = target.z - eye.z;
    const double length = std::sqrt(fx * fx + fy * fy + fz * fz);
    if (!finite(length) || length < 1e-6) {
        return {std::nullopt, Error::degenerate_lens};
    }
    fx /= length;
    fy /= length;
    fz /= length;

    const double horizontal = std::sqrt(fx * fx + fz * fz);
    double rx = 1.0, ry = 0.0, rz = 0.0;
    if (horizontal >= 1e-6) {
        rx = -fz / horizontal;
        ry = 0.0;
        rz = fx / horizontal;
    }
    // u = r x f, identical to templates/lua-game/scripts/camera_projection.lua.
    const double ux = ry * fz - rz * fy;
    const double uy = rz * fx - rx * fz;
    const double uz = rx * fy - ry * fx;
    const double tan_half = std::tan(fov_deg * 0.017453292519943295 * 0.5);
    if (!finite(tan_half) || tan_half <= 0.0) {
        return {std::nullopt, Error::invalid_lens};
    }
    Basis basis;
    basis.eye = eye;
    basis.forward = {fx, fy, fz};
    basis.right = {rx, ry, rz};
    basis.up = {ux, uy, uz};
    basis.tan_half_fov = tan_half;
    basis.near_plane = near_plane;
    return {basis, Error::none};
}

std::optional<Projection> world_to_view(const Basis& basis, Vec3 point, Error* error) noexcept {
    if (!finite_vec(point)) {
        set_error(error, Error::invalid_point);
        return std::nullopt;
    }
    const double dx = point.x - basis.eye.x;
    const double dy = point.y - basis.eye.y;
    const double dz = point.z - basis.eye.z;
    const double depth = basis.forward.x * dx + basis.forward.y * dy + basis.forward.z * dz;
    const double safe_depth = std::max(depth, 1e-4);
    const double scale = (kDesignHeight * 0.5) / (basis.tan_half_fov * safe_depth);
    const double right = basis.right.x * dx + basis.right.y * dy + basis.right.z * dz;
    const double up = basis.up.x * dx + basis.up.y * dy + basis.up.z * dz;
    Projection projection;
    projection.x = kDesignWidth * 0.5 + right * scale;
    projection.y = kDesignHeight * 0.5 - up * scale;
    projection.depth = depth;
    projection.visible = depth > basis.near_plane;
    set_error(error, Error::none);
    return projection;
}

std::optional<Ray> screen_ray(const Basis& basis, double view_x, double view_y,
                              double aspect, Error* error) noexcept {
    if (!finite(view_x) || !finite(view_y) || view_x < 0.0 || view_x > 1.0 ||
        view_y < 0.0 || view_y > 1.0) {
        set_error(error, Error::invalid_view_point);
        return std::nullopt;
    }
    if (!finite(aspect) || aspect <= 0.0 || aspect > 1000.0) {
        set_error(error, Error::invalid_aspect);
        return std::nullopt;
    }
    const double a = (2.0 * view_x - 1.0) * basis.tan_half_fov * aspect;
    const double b = (1.0 - 2.0 * view_y) * basis.tan_half_fov;
    double dx = basis.forward.x + a * basis.right.x + b * basis.up.x;
    double dy = basis.forward.y + a * basis.right.y + b * basis.up.y;
    double dz = basis.forward.z + a * basis.right.z + b * basis.up.z;
    const double length = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (!finite(length) || length < 1e-12) {
        set_error(error, Error::degenerate_lens);
        return std::nullopt;
    }
    Ray ray;
    ray.origin = basis.eye;
    ray.direction = {dx / length, dy / length, dz / length};
    set_error(error, Error::none);
    return ray;
}

std::optional<PlaneHit> view_to_plane(const Basis& basis, double view_x, double view_y,
                                      double aspect, double plane_y,
                                      Error* error) noexcept {
    if (!finite(plane_y)) {
        set_error(error, Error::invalid_plane);
        return std::nullopt;
    }
    Error ray_error = Error::none;
    const auto ray = screen_ray(basis, view_x, view_y, aspect, &ray_error);
    if (!ray) {
        set_error(error, ray_error);
        return std::nullopt;
    }
    if (std::abs(ray->direction.y) < 1e-9) {
        set_error(error, Error::parallel_to_plane);
        return std::nullopt;
    }
    const double t = (plane_y - ray->origin.y) / ray->direction.y;
    if (!finite(t)) {
        set_error(error, Error::invalid_plane);
        return std::nullopt;
    }
    if (t <= 0.0 || t <= basis.near_plane) {
        set_error(error, Error::behind_camera);
        return std::nullopt;
    }
    PlaneHit hit;
    hit.x = ray->origin.x + ray->direction.x * t;
    hit.y = plane_y;
    hit.z = ray->origin.z + ray->direction.z * t;
    hit.depth = t;
    set_error(error, Error::none);
    return hit;
}

} // namespace waterengine::camera_projection