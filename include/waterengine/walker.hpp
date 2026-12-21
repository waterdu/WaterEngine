#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace waterengine {

// Deterministic 60 Hz first-person walker. Pure math: no wall clock, RNG,
// renderer or platform dependencies. World units are meters, Y is up.
struct WalkerBox {
    double min_x = 0.0, min_y = 0.0, min_z = 0.0;
    double max_x = 0.0, max_y = 0.0, max_z = 0.0;
};

struct WalkerRamp {
    double min_x = 0.0, min_z = 0.0, max_x = 0.0, max_z = 0.0;
    double y_min = 0.0, y_max = 0.0;
    bool along_z = false; // false: rises along +X, true: rises along +Z
};

// Uniform-grid heightfield (rows along +Z, columns along +X, cell-centered
// samples at (origin + index * cell_size)). Pure data for deterministic query.
struct WalkerHeightfield {
    double origin_x = 0.0, origin_z = 0.0, cell_size = 1.0;
    uint32_t width = 0, height = 0;
    std::vector<double> heights; // height * width
};

// Arbitrary static triangle mesh for walker collision. Vertices are xyz triples
// and indices are triangle triples (counter-clockwise or clockwise; collision is
// double sided). Pure data; precomputed triangles are cached by Walker.
struct WalkerMesh {
    std::vector<double> vertices;
    std::vector<uint32_t> indices;
};

struct WalkerDynamicBox {
    uint32_t id = 0;
    WalkerBox box;
    bool enabled = true;
};

struct WalkerConfig {
    double radius = 0.35;
    double height = 1.8;
    double eye_height = 1.65;
    double speed = 5.0;
    double gravity = 20.0;
    double jump_speed = 6.0;
    double max_step = 0.30;
    double max_slope_deg = 45.0;
    double ground_snap = 0.25;
    double base_ground = 0.0;
};

struct WalkerInput {
    double forward = 0.0;
    double strafe = 0.0;
    double look_dx_deg = 0.0;
    double look_dy_deg = 0.0;
    bool jump = false;
};

struct WalkerState {
    double x = 0.0, y = 0.0, z = 0.0;
    double yaw_deg = 0.0, pitch_deg = 0.0;
    double eye_x = 0.0, eye_y = 0.0, eye_z = 0.0;
    double vy = 0.0;
    bool grounded = true;
};

class Walker {
public:
    static constexpr double kTickSeconds = 1.0 / 60.0;
    static constexpr std::size_t kMaxBoxes = 256;
    static constexpr std::size_t kMaxRamps = 64;
    static constexpr std::size_t kMaxHeightfields = 4;
    static constexpr std::size_t kMaxHeightfieldSamples = 16384;
    static constexpr std::size_t kMaxMeshes = 8;
    static constexpr std::size_t kMaxMeshTriangles = 8192;
    static constexpr std::size_t kMaxDynamicBoxes = 64;

    explicit Walker(const WalkerConfig& config, WalkerState initial = {});

    bool add_box(const WalkerBox& box);
    bool add_ramp(const WalkerRamp& ramp);
    bool add_heightfield(WalkerHeightfield field);
    bool add_mesh(WalkerMesh mesh);
    // Returns a stable positive handle, or 0 when invalid / limit reached.
    uint32_t add_dynamic_box(const WalkerBox& box, bool enabled = true);
    bool update_dynamic_box(uint32_t id, const WalkerBox& box, bool enabled);
    bool remove_dynamic_box(uint32_t id);
    void set_input(const WalkerInput& input);
    void clear_world();
    void reset(WalkerState state);
    WalkerState step(uint32_t ticks = 1);
    const WalkerState& state() const noexcept { return state_; }
    const WalkerConfig& config() const noexcept { return config_; }
    std::size_t box_count() const noexcept { return boxes_.size(); }
    std::size_t ramp_count() const noexcept { return ramps_.size(); }
    std::size_t heightfield_count() const noexcept { return heightfields_.size(); }
    std::size_t mesh_count() const noexcept { return mesh_count_; }
    std::size_t triangle_count() const noexcept { return triangles_.size(); }
    std::size_t dynamic_box_count() const noexcept { return dynamic_boxes_.size(); }

private:
    struct Triangle {
        double ax = 0.0, ay = 0.0, az = 0.0;
        double bx = 0.0, by = 0.0, bz = 0.0;
        double cx = 0.0, cy = 0.0, cz = 0.0;
        double min_x = 0.0, min_y = 0.0, min_z = 0.0;
        double max_x = 0.0, max_y = 0.0, max_z = 0.0;
        double slope = 0.0; // tan of slope angle; +inf for vertical
    };
    double support_height(double x, double z, double y) const noexcept;
    bool heightfield_blocked(double x, double z, double& height, double& slope) const noexcept;
    bool mesh_blocked(double x, double z) const noexcept;
    bool box_overlaps(double x, double z, const WalkerBox& box, double step_limit) const noexcept;
    void move_x(double amount);
    void move_z(double amount);

    WalkerConfig config_;
    WalkerState state_;
    WalkerInput input_;
    std::vector<WalkerBox> boxes_;
    std::vector<WalkerRamp> ramps_;
    std::vector<WalkerHeightfield> heightfields_;
    std::vector<Triangle> triangles_;
    std::vector<WalkerDynamicBox> dynamic_boxes_;
    std::size_t mesh_count_ = 0;
    uint32_t next_dynamic_box_id_ = 1;
};

} // namespace waterengine