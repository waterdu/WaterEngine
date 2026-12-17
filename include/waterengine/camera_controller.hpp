#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace waterengine::input {

struct CameraConfig {
    float min_distance = 4.0f;          // Demo follow distance in world units
    float max_distance = 12.0f;         // Demo maximum follow distance
    float default_distance = 5.4f;
    float min_pitch = -0.25f;           // radians
    float max_pitch = 1.25f;
    float default_pitch = 0.14f;
    float default_yaw = 0.0f;
    float manual_look_grace_sec = 1.2f; // Time before automatic camera control resumes
    float lock_yaw_speed = 8.0f;        // rad/s
    float mouse_yaw_sens = 0.0065f;
    float mouse_pitch_sens = 0.0055f;
    float wheel_zoom_step = 0.8f;
    float touch_yaw_sens = 0.0065f;
    float touch_pitch_sens = 0.0055f;
    float pinch_zoom_sens = 0.02f;
};

struct TouchPoint {
    int64_t id = 0;
    float x = 0.0f;
    float y = 0.0f;
    bool active = false;
};

// Platform-independent 3D combat camera & input controller.
// Lock-on behavior:
// - PC: right mouse button drag rotates; wheel zooms within [min_distance, max_distance].
// - Mobile: 1-finger drag rotates; 2-finger pinch zooms; touch cancel clears cleanly.
// - Lock-on only aligns yaw (never mutates pitch), yields to manual input + grace period,
//   and pauses yaw auto-follow during lateral strafing (left/right).
class CameraController {
public:
    explicit CameraController(CameraConfig cfg = {});

    // PC mouse & keyboard inputs
    void on_mouse_button(bool is_right_button, bool down);
    void on_mouse_move(float dx, float dy);
    void on_mouse_wheel(float steps);
    void set_strafe(bool left, bool right);

    // Mobile multi-touch inputs (reserved boundary for Android)
    void on_touch_down(int64_t finger_id, float x, float y);
    void on_touch_move(int64_t finger_id, float x, float y);
    void on_touch_up(int64_t finger_id);
    void on_touch_cancel(int64_t finger_id);

    // Lock-on & lifecycle
    void set_locked(bool locked) { locked_ = locked; }
    void toggle_lock() { locked_ = !locked_; }
    void on_focus_lost();
    void reset();

    // Advances grace timer and applies yaw-only lock-on alignment when eligible.
    void update(float dt_sec, float self_x, float self_z, float target_x, float target_z);

    float yaw() const { return yaw_; }
    float pitch() const { return pitch_; }
    float distance() const { return distance_; }
    float distance_meters() const { return distance_ * 0.5f; } // 1 unit ~= 0.5m
    bool locked() const { return locked_; }
    bool right_dragging() const { return right_dragging_; }
    bool is_strafing() const { return strafe_left_ != strafe_right_; }
    float grace_remaining() const { return grace_remaining_; }
    size_t active_touch_count() const;

    const CameraConfig& config() const { return cfg_; }

private:
    static float wrap_angle(float rad);
    bool manual_input_active() const;
    TouchPoint* find_touch(int64_t finger_id);
    void refresh_pinch_baseline();

    CameraConfig cfg_;
    float yaw_ = 0.0f;
    float pitch_ = 0.0f;
    float distance_ = 5.4f;
    bool locked_ = false;
    bool right_dragging_ = false;
    bool strafe_left_ = false;
    bool strafe_right_ = false;
    float grace_remaining_ = 0.0f;

    std::array<TouchPoint, 4> touches_{};
    bool pinch_active_ = false;
    float prev_pinch_dist_ = 0.0f;
};

} // namespace waterengine::input
