#include "waterengine/walker.hpp"

#include <algorithm>
#include <cmath>

namespace waterengine {
namespace {

bool finite(double value) noexcept { return std::isfinite(value); }

double clampd(double value, double low, double high) noexcept {
    return std::max(low, std::min(high, value));
}

void refresh_eye(WalkerState& state, double eye_height) noexcept {
    state.eye_x = state.x;
    state.eye_y = state.y + eye_height;
    state.eye_z = state.z;
}

double horizontal_distance(double ax, double az, double bx, double bz) noexcept {
    return std::sqrt((ax - bx) * (ax - bx) + (az - bz) * (az - bz));
}

bool valid_box(const WalkerBox& box) noexcept {
    return finite(box.min_x) && finite(box.min_y) && finite(box.min_z) &&
        finite(box.max_x) && finite(box.max_y) && finite(box.max_z) &&
        box.max_x > box.min_x && box.max_y > box.min_y && box.max_z > box.min_z;
}

struct MeshSample {
    double height = 0.0;
    double distance = 0.0;
};

void closest_point_segment_2d(double px, double pz, double ax, double az, double bx, double bz,
                              double ay, double by, MeshSample& out) noexcept {
    const double dx = bx - ax, dz = bz - az;
    const double len2 = dx * dx + dz * dz;
    const double t = len2 > 1e-18 ? clampd(((px - ax) * dx + (pz - az) * dz) / len2, 0.0, 1.0) : 0.0;
    const double qx = ax + dx * t, qz = az + dz * t;
    const double d = horizontal_distance(px, pz, qx, qz);
    if (d < out.distance) {
        out.distance = d;
        out.height = ay + (by - ay) * t;
    }
}

template <typename Triangle>
MeshSample sample_mesh_triangle(const Triangle& t, double x, double z) noexcept {
    MeshSample out;
    out.distance = 1e300;
    const double v0x = t.bx - t.ax, v0z = t.bz - t.az;
    const double v1x = t.cx - t.ax, v1z = t.cz - t.az;
    const double v2x = x - t.ax, v2z = z - t.az;
    const double d00 = v0x * v0x + v0z * v0z;
    const double d01 = v0x * v1x + v0z * v1z;
    const double d11 = v1x * v1x + v1z * v1z;
    const double d20 = v2x * v0x + v2z * v0z;
    const double d21 = v2x * v1x + v2z * v1z;
    const double denom = d00 * d11 - d01 * d01;
    if (std::abs(denom) > 1e-18) {
        const double v = (d11 * d20 - d01 * d21) / denom;
        const double w = (d00 * d21 - d01 * d20) / denom;
        const double u = 1.0 - v - w;
        if (u >= -1e-9 && v >= -1e-9 && w >= -1e-9) {
            out.distance = 0.0;
            out.height = u * t.ay + v * t.by + w * t.cy;
            return out;
        }
    }
    closest_point_segment_2d(x, z, t.ax, t.az, t.bx, t.bz, t.ay, t.by, out);
    closest_point_segment_2d(x, z, t.bx, t.bz, t.cx, t.cz, t.by, t.cy, out);
    closest_point_segment_2d(x, z, t.cx, t.cz, t.ax, t.az, t.cy, t.ay, out);
    return out;
}

struct HeightSample {
    double height = 0.0;
    double slope = 0.0; // gradient magnitude (tan of slope angle)
};

bool sample_heightfield(const WalkerHeightfield& field, double x, double z, HeightSample& out) noexcept {
    if (field.width < 2 || field.height < 2 || field.heights.size() !=
        static_cast<std::size_t>(field.width) * field.height) return false;
    const double fx = (x - field.origin_x) / field.cell_size;
    const double fz = (z - field.origin_z) / field.cell_size;
    const double max_fx = double(field.width - 1), max_fz = double(field.height - 1);
    if (fx < -1e-9 || fz < -1e-9 || fx > max_fx + 1e-9 || fz > max_fz + 1e-9) return false;
    const double cx = std::clamp(fx, 0.0, max_fx), cz = std::clamp(fz, 0.0, max_fz);
    const uint32_t ix = std::min<uint32_t>(static_cast<uint32_t>(cx), field.width - 2);
    const uint32_t iz = std::min<uint32_t>(static_cast<uint32_t>(cz), field.height - 2);
    const double tx = cx - double(ix), tz = cz - double(iz);
    const auto at = [&](uint32_t cx, uint32_t cz) {
        return field.heights[static_cast<std::size_t>(cz) * field.width + cx];
    };
    const double h00 = at(ix, iz), h10 = at(ix + 1, iz);
    const double h01 = at(ix, iz + 1), h11 = at(ix + 1, iz + 1);
    const double bottom = h00 + (h10 - h00) * tx;
    const double top = h01 + (h11 - h01) * tx;
    out.height = bottom + (top - bottom) * tz;
    const double dx = ((h10 - h00) * (1.0 - tz) + (h11 - h01) * tz) / field.cell_size;
    const double dz = ((h01 - h00) * (1.0 - tx) + (h11 - h10) * tx) / field.cell_size;
    out.slope = std::sqrt(dx * dx + dz * dz);
    return true;
}

} // namespace

Walker::Walker(const WalkerConfig& config, WalkerState initial) : config_(config), state_(initial) {
    state_.yaw_deg = clampd(finite(state_.yaw_deg) ? state_.yaw_deg : 0.0, -3600.0, 3600.0);
    state_.pitch_deg = clampd(finite(state_.pitch_deg) ? state_.pitch_deg : 0.0, -85.0, 85.0);
    if (!finite(state_.x)) state_.x = 0.0;
    if (!finite(state_.y)) state_.y = 0.0;
    if (!finite(state_.z)) state_.z = 0.0;
    if (!finite(state_.vy)) state_.vy = 0.0;
    refresh_eye(state_, config_.eye_height);
}

bool Walker::add_box(const WalkerBox& box) {
    if (boxes_.size() >= kMaxBoxes) return false;
    if (!valid_box(box)) return false;
    boxes_.push_back(box);
    return true;
}

uint32_t Walker::add_dynamic_box(const WalkerBox& box, bool enabled) {
    if (dynamic_boxes_.size() >= kMaxDynamicBoxes) return 0;
    if (!valid_box(box)) return 0;
    uint32_t id = next_dynamic_box_id_++;
    if (id == 0) id = next_dynamic_box_id_++;
    dynamic_boxes_.push_back(WalkerDynamicBox{id, box, enabled});
    return id;
}

bool Walker::update_dynamic_box(uint32_t id, const WalkerBox& box, bool enabled) {
    if (!valid_box(box)) return false;
    for (auto& entry : dynamic_boxes_) {
        if (entry.id != id) continue;
        entry.box = box;
        entry.enabled = enabled;
        return true;
    }
    return false;
}

bool Walker::remove_dynamic_box(uint32_t id) {
    for (auto it = dynamic_boxes_.begin(); it != dynamic_boxes_.end(); ++it) {
        if (it->id != id) continue;
        dynamic_boxes_.erase(it);
        return true;
    }
    return false;
}

bool Walker::add_mesh(WalkerMesh mesh) {
    if (mesh_count_ >= kMaxMeshes) return false;
    if (mesh.vertices.empty() || mesh.indices.empty()) return false;
    if (mesh.vertices.size() % 3 != 0 || mesh.indices.size() % 3 != 0) return false;
    const std::size_t vertex_count = mesh.vertices.size() / 3;
    const std::size_t tri_count = mesh.indices.size() / 3;
    if (tri_count == 0 || triangles_.size() + tri_count > kMaxMeshTriangles) return false;
    for (double value : mesh.vertices) if (!finite(value) || std::abs(value) > 100000.0) return false;
    for (uint32_t index : mesh.indices) if (static_cast<std::size_t>(index) >= vertex_count) return false;

    std::vector<Triangle> parsed;
    parsed.reserve(tri_count);
    const auto vertex_y = [&](uint32_t index) { return mesh.vertices[static_cast<std::size_t>(index) * 3 + 1]; };
    for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
        const uint32_t ia = mesh.indices[i], ib = mesh.indices[i + 1], ic = mesh.indices[i + 2];
        const std::size_t a = static_cast<std::size_t>(ia) * 3;
        const std::size_t b = static_cast<std::size_t>(ib) * 3;
        const std::size_t c = static_cast<std::size_t>(ic) * 3;
        const double ax = mesh.vertices[a], ay = vertex_y(ia), az = mesh.vertices[a + 2];
        const double bx = mesh.vertices[b], by = vertex_y(ib), bz = mesh.vertices[b + 2];
        const double cx = mesh.vertices[c], cy = vertex_y(ic), cz = mesh.vertices[c + 2];
        const double ux = bx - ax, uy = by - ay, uz = bz - az;
        const double vx = cx - ax, vy = cy - ay, vz = cz - az;
        const double nx = uy * vz - uz * vy;
        const double ny = uz * vx - ux * vz;
        const double nz = ux * vy - uy * vx;
        const double area2 = std::sqrt(nx * nx + ny * ny + nz * nz);
        if (area2 <= 1e-12) continue; // degenerate triangle contributes no surface
        Triangle tri;
        tri.ax = ax; tri.ay = ay; tri.az = az;
        tri.bx = bx; tri.by = by; tri.bz = bz;
        tri.cx = cx; tri.cy = cy; tri.cz = cz;
        tri.min_x = std::min({ax, bx, cx}); tri.max_x = std::max({ax, bx, cx});
        tri.min_y = std::min({ay, by, cy}); tri.max_y = std::max({ay, by, cy});
        tri.min_z = std::min({az, bz, cz}); tri.max_z = std::max({az, bz, cz});
        const double abs_ny = std::abs(ny);
        tri.slope = abs_ny > 1e-12 ? std::sqrt(nx * nx + nz * nz) / abs_ny : 1e30;
        parsed.push_back(tri);
    }
    if (parsed.empty()) return false;
    triangles_.insert(triangles_.end(), parsed.begin(), parsed.end());
    ++mesh_count_;
    return true;
}

bool Walker::add_ramp(const WalkerRamp& ramp) {
    if (ramps_.size() >= kMaxRamps) return false;
    if (!finite(ramp.min_x) || !finite(ramp.min_z) || !finite(ramp.max_x) || !finite(ramp.max_z) ||
        !finite(ramp.y_min) || !finite(ramp.y_max)) return false;
    if (!(ramp.max_x > ramp.min_x) || !(ramp.max_z > ramp.min_z)) return false;
    ramps_.push_back(ramp);
    return true;
}

bool Walker::add_heightfield(WalkerHeightfield field) {
    if (heightfields_.size() >= kMaxHeightfields) return false;
    if (!finite(field.origin_x) || !finite(field.origin_z) || !finite(field.cell_size)) return false;
    if (!(field.cell_size >= 0.05) || field.cell_size > 1000.0) return false;
    if (field.width < 2 || field.height < 2 || field.width > 257 || field.height > 257) return false;
    const std::size_t samples = static_cast<std::size_t>(field.width) * field.height;
    if (samples > kMaxHeightfieldSamples || field.heights.size() != samples) return false;
    for (double value : field.heights) if (!finite(value) || value < -10000.0 || value > 10000.0) return false;
    heightfields_.push_back(std::move(field));
    return true;
}

bool Walker::heightfield_blocked(double x, double z, double& height, double& slope) const noexcept {
    const double tan_limit = std::tan(config_.max_slope_deg * 0.017453292519943295);
    for (const auto& field : heightfields_) {
        HeightSample sample;
        if (!sample_heightfield(field, x, z, sample)) continue;
        height = sample.height;
        slope = sample.slope;
        if (sample.slope > tan_limit + 1e-9 && sample.height > state_.y + config_.max_step + 1e-6) return true;
    }
    return false;
}

void Walker::set_input(const WalkerInput& input) {
    input_.forward = clampd(finite(input.forward) ? input.forward : 0.0, -1.0, 1.0);
    input_.strafe = clampd(finite(input.strafe) ? input.strafe : 0.0, -1.0, 1.0);
    input_.look_dx_deg = clampd(finite(input.look_dx_deg) ? input.look_dx_deg : 0.0, -360.0, 360.0);
    input_.look_dy_deg = clampd(finite(input.look_dy_deg) ? input.look_dy_deg : 0.0, -360.0, 360.0);
    input_.jump = input.jump;
}

void Walker::clear_world() {
    boxes_.clear();
    ramps_.clear();
    heightfields_.clear();
    triangles_.clear();
    dynamic_boxes_.clear();
    mesh_count_ = 0;
}

void Walker::reset(WalkerState state) {
    if (!finite(state.x)) state.x = 0.0;
    if (!finite(state.y)) state.y = 0.0;
    if (!finite(state.z)) state.z = 0.0;
    if (!finite(state.yaw_deg)) state.yaw_deg = 0.0;
    if (!finite(state.pitch_deg)) state.pitch_deg = 0.0;
    if (!finite(state.vy)) state.vy = 0.0;
    state.pitch_deg = clampd(state.pitch_deg, -85.0, 85.0);
    state_ = state;
    input_ = {};
    refresh_eye(state_, config_.eye_height);
}

double Walker::support_height(double x, double z, double y) const noexcept {
    double best = config_.base_ground;
    const double step_limit = y + config_.max_step + 1e-6;
    const auto consider_box = [&](const WalkerBox& box) {
        if (box.max_y > step_limit) return;
        const double cx = clampd(x, box.min_x, box.max_x);
        const double cz = clampd(z, box.min_z, box.max_z);
        if (horizontal_distance(x, z, cx, cz) <= config_.radius + 1e-6) best = std::max(best, box.max_y);
    };
    for (const auto& box : boxes_) consider_box(box);
    for (const auto& entry : dynamic_boxes_) if (entry.enabled) consider_box(entry.box);
    const double tan_limit = std::tan(config_.max_slope_deg * 0.017453292519943295);
    for (const auto& ramp : ramps_) {
        if (x < ramp.min_x || x > ramp.max_x || z < ramp.min_z || z > ramp.max_z) continue;
        const bool along_z = ramp.along_z;
        const double length = along_z ? ramp.max_z - ramp.min_z : ramp.max_x - ramp.min_x;
        const double t = clampd(along_z ? (z - ramp.min_z) / length : (x - ramp.min_x) / length, 0.0, 1.0);
        const double rise = std::abs(ramp.y_max - ramp.y_min);
        if (length <= 1e-9 || rise / length > tan_limit + 1e-9) continue;
        const double height = ramp.y_min + (ramp.y_max - ramp.y_min) * t;
        if (height <= step_limit) best = std::max(best, height);
    }
    for (const auto& field : heightfields_) {
        HeightSample sample;
        if (!sample_heightfield(field, x, z, sample)) continue;
        if (sample.slope > tan_limit + 1e-9) continue;
        if (sample.height <= step_limit) best = std::max(best, sample.height);
    }
    const double reach = config_.radius + 1e-6;
    for (const auto& tri : triangles_) {
        if (x < tri.min_x - reach || x > tri.max_x + reach ||
            z < tri.min_z - reach || z > tri.max_z + reach) continue;
        if (tri.slope > tan_limit + 1e-9) continue;
        const MeshSample sample = sample_mesh_triangle(tri, x, z);
        if (sample.distance <= reach && sample.height <= step_limit) best = std::max(best, sample.height);
    }
    return best;
}

bool Walker::box_overlaps(double x, double z, const WalkerBox& box, double step_limit) const noexcept {
    if (box.max_y <= step_limit) return false;
    if (!(state_.y < box.max_y - 1e-6 && state_.y + config_.height > box.min_y + 1e-6)) return false;
    const double cx = clampd(x, box.min_x, box.max_x);
    const double cz = clampd(z, box.min_z, box.max_z);
    return horizontal_distance(x, z, cx, cz) < config_.radius - 1e-9;
}

bool Walker::mesh_blocked(double x, double z) const noexcept {
    if (triangles_.empty()) return false;
    const double tan_limit = std::tan(config_.max_slope_deg * 0.017453292519943295);
    const double step_limit = state_.y + config_.max_step + 1e-6;
    const double body_top = state_.y + config_.height;
    const double reach = config_.radius - 1e-9;
    for (const auto& tri : triangles_) {
        if (tri.max_y <= step_limit) continue; // below step height, handled by ground snap
        if (tri.max_y <= state_.y + 1e-6 || tri.min_y >= body_top - 1e-6) continue;
        if (x < tri.min_x - reach || x > tri.max_x + reach ||
            z < tri.min_z - reach || z > tri.max_z + reach) continue;
        if (tri.slope <= tan_limit + 1e-9 && tri.min_y <= step_limit) continue; // walkable ramp/floor
        const MeshSample sample = sample_mesh_triangle(tri, x, z);
        if (sample.distance < reach) return true;
    }
    return false;
}

void Walker::move_x(double amount) {
    if (amount == 0.0) return;
    double next = state_.x + amount;
    const double step_limit = state_.y + config_.max_step + 1e-6;
    const auto push_box = [&](const WalkerBox& box) {
        if (!box_overlaps(next, state_.z, box, step_limit)) return;
        next = amount > 0.0 ? box.min_x - config_.radius : box.max_x + config_.radius;
    };
    for (const auto& box : boxes_) push_box(box);
    for (const auto& entry : dynamic_boxes_) if (entry.enabled) push_box(entry.box);
    if (mesh_blocked(next, state_.z)) {
        if (!mesh_blocked(state_.x, state_.z)) {
            double lo = state_.x, hi = next;
            for (int i = 0; i < 12; ++i) {
                const double mid = (lo + hi) * 0.5;
                if (mesh_blocked(mid, state_.z)) hi = mid; else lo = mid;
            }
            next = lo;
        } else {
            next = state_.x;
        }
    }
    double h = 0.0, slope = 0.0;
    if (heightfield_blocked(next, state_.z, h, slope)) next = state_.x;
    state_.x = next;
}

void Walker::move_z(double amount) {
    if (amount == 0.0) return;
    double next = state_.z + amount;
    const double step_limit = state_.y + config_.max_step + 1e-6;
    const auto push_box = [&](const WalkerBox& box) {
        if (!box_overlaps(state_.x, next, box, step_limit)) return;
        next = amount > 0.0 ? box.min_z - config_.radius : box.max_z + config_.radius;
    };
    for (const auto& box : boxes_) push_box(box);
    for (const auto& entry : dynamic_boxes_) if (entry.enabled) push_box(entry.box);
    if (mesh_blocked(state_.x, next)) {
        if (!mesh_blocked(state_.x, state_.z)) {
            double lo = state_.z, hi = next;
            for (int i = 0; i < 12; ++i) {
                const double mid = (lo + hi) * 0.5;
                if (mesh_blocked(state_.x, mid)) hi = mid; else lo = mid;
            }
            next = lo;
        } else {
            next = state_.z;
        }
    }
    double h = 0.0, slope = 0.0;
    if (heightfield_blocked(state_.x, next, h, slope)) next = state_.z;
    state_.z = next;
}

WalkerState Walker::step(uint32_t ticks) {
    for (uint32_t tick = 0; tick < ticks; ++tick) {
        state_.yaw_deg += input_.look_dx_deg;
        state_.pitch_deg = clampd(state_.pitch_deg + input_.look_dy_deg, -85.0, 85.0);
        input_.look_dx_deg = 0.0;
        input_.look_dy_deg = 0.0;

        // Yaw 0 looks toward -Z; +90 degrees looks toward +X.
        const double yaw = state_.yaw_deg * 0.017453292519943295;
        const double fx = std::sin(yaw), fz = -std::cos(yaw);
        const double rx = std::cos(yaw), rz = std::sin(yaw);
        double mx = fx * input_.forward + rx * input_.strafe;
        double mz = fz * input_.forward + rz * input_.strafe;
        const double mag = std::sqrt(mx * mx + mz * mz);
        if (mag > 1.0) { mx /= mag; mz /= mag; }

        const double dx = mx * config_.speed * kTickSeconds;
        const double dz = mz * config_.speed * kTickSeconds;
        const double max_move = std::max(std::abs(dx), std::abs(dz));
        const int substeps = std::clamp(static_cast<int>(std::ceil(max_move / std::max(config_.radius * 0.5, 0.05))), 1, 16);
        for (int s = 0; s < substeps; ++s) {
            move_x(dx / substeps);
            move_z(dz / substeps);
        }
        refresh_eye(state_, config_.eye_height);

        if (state_.grounded) {
            const double support = support_height(state_.x, state_.z, state_.y);
            if (support < state_.y - config_.ground_snap) state_.grounded = false;
            else if (support >= state_.y - config_.ground_snap && support <= state_.y + config_.max_step + 1e-6) {
                state_.y = support;
                state_.vy = 0.0;
            }
        }
        if (input_.jump && state_.grounded) {
            state_.vy = config_.jump_speed;
            state_.grounded = false;
        }
        input_.jump = false;

        if (!state_.grounded) {
            state_.vy -= config_.gravity * kTickSeconds;
            state_.y += state_.vy * kTickSeconds;
            const double support = support_height(state_.x, state_.z, state_.y);
            if (state_.y <= support + 1e-6 && state_.vy <= 0.0) {
                state_.y = support;
                state_.vy = 0.0;
                state_.grounded = true;
            }
        }
        refresh_eye(state_, config_.eye_height);
    }
    return state_;
}

} // namespace waterengine