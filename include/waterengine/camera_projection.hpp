#pragma once

#include <optional>

namespace waterengine::camera_projection {

// Right-handed, Y-up world space. One world unit is one meter. The normalized
// view coordinates used by screen_ray()/view_to_plane() have (0, 0) at the
// top-left corner of the view and (1, 1) at the bottom-right, matching
// PreviewPointerEvent.view_x/view_y and the pure-Lua WECamera helper.
inline constexpr double kDesignWidth = 1280.0;
inline constexpr double kDesignHeight = 720.0;
inline constexpr double kDefaultNear = 0.1;

struct Vec3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

struct Basis {
    Vec3 eye{};
    Vec3 forward{};
    Vec3 right{};
    Vec3 up{};
    double tan_half_fov = 0.0;
    double near_plane = kDefaultNear;
};

enum class Error {
    none,
    invalid_lens,
    degenerate_lens,
    invalid_point,
    invalid_view_point,
    invalid_aspect,
    invalid_plane,
    parallel_to_plane,
    behind_camera,
};

const char* error_code(Error error) noexcept;

struct BasisResult {
    std::optional<Basis> basis;
    Error error = Error::none;
};

// Builds an orthonormal look-at basis. Never throws; invalid input returns
// std::nullopt with a stable error code for Lua and diagnostics.
BasisResult make_basis(Vec3 eye, Vec3 target, double fov_deg,
                       double near_plane = kDefaultNear) noexcept;

struct Projection {
    double x = 0.0;       // design-canvas pixel x in [0, 1280] outside the edges
    double y = 0.0;       // design-canvas pixel y in [0, 720] outside the edges
    double depth = 0.0;   // meters along the forward axis
    bool visible = false; // depth > near_plane
};

std::optional<Projection> world_to_view(const Basis& basis, Vec3 point,
                                        Error* error = nullptr) noexcept;

struct Ray {
    Vec3 origin{};
    Vec3 direction{}; // unit length
};

std::optional<Ray> screen_ray(const Basis& basis, double view_x, double view_y,
                              double aspect, Error* error = nullptr) noexcept;

struct PlaneHit {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double depth = 0.0; // distance along the ray in meters
};

std::optional<PlaneHit> view_to_plane(const Basis& basis, double view_x, double view_y,
                                      double aspect, double plane_y,
                                      Error* error = nullptr) noexcept;

} // namespace waterengine::camera_projection