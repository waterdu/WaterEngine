#include "waterengine/camera_controller.hpp"

#include <algorithm>
#include <cmath>

namespace waterengine::input {
namespace {
constexpr float kPi = 3.14159265358979323846f;
} // namespace

CameraController::CameraController(CameraConfig cfg) : cfg_(cfg) {
    reset();
}

float CameraController::wrap_angle(float rad) {
    while (rad > kPi) rad -= 2.0f * kPi;
    while (rad < -kPi) rad += 2.0f * kPi;
    return rad;
}

void CameraController::reset() {
    yaw_ = cfg_.default_yaw;
    pitch_ = std::clamp(cfg_.default_pitch, cfg_.min_pitch, cfg_.max_pitch);
    distance_ = std::clamp(cfg_.default_distance, cfg_.min_distance, cfg_.max_distance);
    grace_remaining_ = 0.0f;
    right_dragging_ = false;
    strafe_left_ = false;
    strafe_right_ = false;
    pinch_active_ = false;
    prev_pinch_dist_ = 0.0f;
    for (auto& t : touches_) t = {};
}

void CameraController::on_focus_lost() {
    right_dragging_ = false;
    strafe_left_ = false;
    strafe_right_ = false;
    pinch_active_ = false;
    prev_pinch_dist_ = 0.0f;
    for (auto& t : touches_) t = {};
}

void CameraController::on_mouse_button(bool is_right_button, bool down) {
    if (!is_right_button) return; // PC: only right mouse button drags camera.
    if (right_dragging_ && !down) {
        grace_remaining_ = cfg_.manual_look_grace_sec;
    }
    right_dragging_ = down;
    if (down) {
        grace_remaining_ = cfg_.manual_look_grace_sec;
    }
}

void CameraController::on_mouse_move(float dx, float dy) {
    if (!right_dragging_) return;
    yaw_ = wrap_angle(yaw_ - dx * cfg_.mouse_yaw_sens);
    pitch_ = std::clamp(pitch_ + dy * cfg_.mouse_pitch_sens, cfg_.min_pitch, cfg_.max_pitch);
    grace_remaining_ = cfg_.manual_look_grace_sec;
}

void CameraController::on_mouse_wheel(float steps) {
    if (steps == 0.0f) return;
    distance_ = std::clamp(distance_ - steps * cfg_.wheel_zoom_step, cfg_.min_distance, cfg_.max_distance);
    grace_remaining_ = cfg_.manual_look_grace_sec;
}

void CameraController::set_strafe(bool left, bool right) {
    strafe_left_ = left;
    strafe_right_ = right;
}

size_t CameraController::active_touch_count() const {
    size_t n = 0;
    for (const auto& t : touches_) {
        if (t.active) ++n;
    }
    return n;
}

TouchPoint* CameraController::find_touch(int64_t finger_id) {
    for (auto& t : touches_) {
        if (t.active && t.id == finger_id) return &t;
    }
    return nullptr;
}

void CameraController::refresh_pinch_baseline() {
    const TouchPoint* first = nullptr;
    const TouchPoint* second = nullptr;
    for (const auto& t : touches_) {
        if (!t.active) continue;
        if (!first) first = &t;
        else if (!second) { second = &t; break; }
    }
    if (first && second) {
        pinch_active_ = true;
        prev_pinch_dist_ = std::hypot(second->x - first->x, second->y - first->y);
    } else {
        pinch_active_ = false;
        prev_pinch_dist_ = 0.0f;
    }
}

void CameraController::on_touch_down(int64_t finger_id, float x, float y) {
    if (auto* existing = find_touch(finger_id)) {
        existing->x = x;
        existing->y = y;
    } else {
        for (auto& t : touches_) {
            if (!t.active) {
                t = {finger_id, x, y, true};
                break;
            }
        }
    }
    grace_remaining_ = cfg_.manual_look_grace_sec;
    refresh_pinch_baseline();
}

void CameraController::on_touch_move(int64_t finger_id, float x, float y) {
    auto* pt = find_touch(finger_id);
    if (!pt) return;
    const float dx = x - pt->x;
    const float dy = y - pt->y;
    pt->x = x;
    pt->y = y;

    const size_t count = active_touch_count();
    if (count == 1) {
        yaw_ = wrap_angle(yaw_ - dx * cfg_.touch_yaw_sens);
        pitch_ = std::clamp(pitch_ + dy * cfg_.touch_pitch_sens, cfg_.min_pitch, cfg_.max_pitch);
        grace_remaining_ = cfg_.manual_look_grace_sec;
    } else if (count >= 2) {
        const TouchPoint* first = nullptr;
        const TouchPoint* second = nullptr;
        for (const auto& t : touches_) {
            if (!t.active) continue;
            if (!first) first = &t;
            else if (!second) { second = &t; break; }
        }
        if (first && second) {
            const float cur_dist = std::hypot(second->x - first->x, second->y - first->y);
            if (pinch_active_) {
                const float delta = cur_dist - prev_pinch_dist_;
                distance_ = std::clamp(distance_ - delta * cfg_.pinch_zoom_sens,
                                       cfg_.min_distance, cfg_.max_distance);
                grace_remaining_ = cfg_.manual_look_grace_sec;
            }
            prev_pinch_dist_ = cur_dist;
            pinch_active_ = true;
        }
    }
}

void CameraController::on_touch_up(int64_t finger_id) {
    if (auto* pt = find_touch(finger_id)) {
        *pt = {};
        grace_remaining_ = cfg_.manual_look_grace_sec;
    }
    refresh_pinch_baseline();
}

void CameraController::on_touch_cancel(int64_t finger_id) {
    if (auto* pt = find_touch(finger_id)) {
        *pt = {};
    }
    refresh_pinch_baseline();
}

bool CameraController::manual_input_active() const {
    return right_dragging_ || active_touch_count() > 0;
}

void CameraController::update(float dt_sec, float self_x, float self_z, float target_x, float target_z) {
    const float dt = std::clamp(dt_sec, 0.0f, 0.1f);
    if (!manual_input_active() && grace_remaining_ > 0.0f) {
        grace_remaining_ = std::max(0.0f, grace_remaining_ - dt);
    }

    // Auto lock-on: only aligns yaw (never mutates pitch), yields during manual input,
    // ManualLookGrace, and lateral strafing (left/right).
    if (!locked_ || manual_input_active() || grace_remaining_ > 0.0f || is_strafing()) {
        return;
    }
    const float dx = target_x - self_x;
    const float dz = target_z - self_z;
    if (dx * dx + dz * dz < 1e-6f) return;

    // Camera sits behind self looking toward target: eye offset uses (sin(yaw), cos(yaw)),
    // so looking from eye toward target along (dx, dz) corresponds to yaw = atan2(-dx, -dz).
    const float desired_yaw = std::atan2(-dx, -dz);
    const float diff = wrap_angle(desired_yaw - yaw_);
    const float max_step = cfg_.lock_yaw_speed * dt;
    if (std::abs(diff) <= max_step) {
        yaw_ = desired_yaw;
    } else {
        yaw_ = wrap_angle(yaw_ + (diff > 0.0f ? max_step : -max_step));
    }
}

} // namespace waterengine::input
