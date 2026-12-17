#include "waterengine/camera_controller.hpp"

#include <cmath>
#include <iostream>

namespace {
bool approx(float a, float b, float eps = 1e-3f) {
    return std::abs(a - b) <= eps;
}
} // namespace

int main() {
    using namespace waterengine::input;
    CameraController cam;

    // 1. PC: left mouse drag must NOT rotate; right mouse drag rotates & clamps pitch.
    const float yaw0 = cam.yaw();
    const float pitch0 = cam.pitch();
    cam.on_mouse_button(false, true);
    cam.on_mouse_move(100.0f, 50.0f);
    cam.on_mouse_button(false, false);
    if (!approx(cam.yaw(), yaw0) || !approx(cam.pitch(), pitch0)) {
        std::cerr << "FAIL [left_drag_should_ignore]\n";
        return 1;
    }

    cam.on_mouse_button(true, true);
    cam.on_mouse_move(100.0f, 5000.0f); // huge dy should clamp to max_pitch
    if (!cam.right_dragging() || cam.yaw() >= yaw0 || !approx(cam.pitch(), cam.config().max_pitch)) {
        std::cerr << "FAIL [right_drag_and_clamp]\n";
        return 1;
    }
    cam.on_mouse_button(true, false);
    if (cam.right_dragging() || !approx(cam.grace_remaining(), cam.config().manual_look_grace_sec)) {
        std::cerr << "FAIL [right_release_grace]\n";
        return 1;
    }

    // 2. Wheel zoom clamped strictly to [4.0, 12.0].
    cam.on_mouse_wheel(100.0f);
    if (!approx(cam.distance(), cam.config().min_distance)) {
        std::cerr << "FAIL [zoom_min_clamp]\n";
        return 1;
    }
    cam.on_mouse_wheel(-100.0f);
    if (!approx(cam.distance(), cam.config().max_distance)) {
        std::cerr << "FAIL [zoom_max_clamp]\n";
        return 1;
    }

    // 3. Lock-on aligns yaw ONLY (never mutates pitch) and respects ManualLookGrace = 1.2s.
    cam.reset();
    cam.set_locked(true);
    cam.on_mouse_button(true, true);
    cam.on_mouse_move(0.0f, 60.0f); // set a custom pitch preference
    const float custom_pitch = cam.pitch();
    const float manual_yaw = cam.yaw();
    cam.on_mouse_button(true, false);

    // Advance 0.6s (< 1.2s grace): lock-on must NOT take over yaw.
    for (int i = 0; i < 6; ++i) cam.update(0.1f, 0.0f, 0.0f, 10.0f, 0.0f);
    if (!approx(cam.yaw(), manual_yaw) || !approx(cam.pitch(), custom_pitch)) {
        std::cerr << "FAIL [grace_period_hold]: yaw=" << cam.yaw() << " expected=" << manual_yaw << '\n';
        return 1;
    }

    // Advance another 1.5s (past 1.2s grace): lock-on aligns yaw toward target (+X => desired_yaw = -pi/2), pitch untouched.
    for (int i = 0; i < 15; ++i) cam.update(0.1f, 0.0f, 0.0f, 10.0f, 0.0f);
    const float expected_yaw = std::atan2(-10.0f, 0.0f);
    if (!approx(cam.yaw(), expected_yaw, 0.02f) || !approx(cam.pitch(), custom_pitch)) {
        std::cerr << "FAIL [lock_yaw_only]: yaw=" << cam.yaw() << " expected=" << expected_yaw
                  << " pitch=" << cam.pitch() << " custom_pitch=" << custom_pitch << '\n';
        return 1;
    }

    // 4. Lateral strafing (left or right) pauses yaw auto-follow; stopping strafe resumes it.
    cam.set_strafe(true, false);
    const float yaw_before_strafe = cam.yaw();
    for (int i = 0; i < 10; ++i) cam.update(0.1f, 0.0f, 0.0f, -10.0f, 0.0f); // target moved to -X
    if (!approx(cam.yaw(), yaw_before_strafe)) {
        std::cerr << "FAIL [strafe_pause_lock]\n";
        return 1;
    }
    cam.set_strafe(false, false);
    for (int i = 0; i < 15; ++i) cam.update(0.1f, 0.0f, 0.0f, -10.0f, 0.0f);
    const float expected_neg_x = std::atan2(10.0f, 0.0f);
    if (!approx(cam.yaw(), expected_neg_x, 0.02f)) {
        std::cerr << "FAIL [strafe_resume_lock]: yaw=" << cam.yaw() << " expected=" << expected_neg_x << '\n';
        return 1;
    }

    // 5. Multi-touch: 1-finger rotate, 2-finger pinch zoom, touch cancel & focus lost cleanup.
    cam.reset();
    const float ty0 = cam.yaw();
    cam.on_touch_down(1, 100.0f, 100.0f);
    cam.on_touch_move(1, 160.0f, 120.0f);
    if (cam.active_touch_count() != 1 || cam.yaw() >= ty0) {
        std::cerr << "FAIL [touch_1_rotate]\n";
        return 1;
    }
    const float dist_before_pinch = cam.distance();
    cam.on_touch_down(2, 260.0f, 120.0f); // distance = 100
    cam.on_touch_move(2, 360.0f, 120.0f); // distance = 200 (spread => zoom in => smaller distance)
    if (cam.active_touch_count() != 2 || cam.distance() >= dist_before_pinch) {
        std::cerr << "FAIL [touch_2_pinch]\n";
        return 1;
    }
    cam.on_touch_cancel(2);
    if (cam.active_touch_count() != 1) {
        std::cerr << "FAIL [touch_cancel_single]\n";
        return 1;
    }
    cam.on_mouse_button(true, true);
    cam.set_strafe(true, false);
    cam.on_focus_lost();
    if (cam.active_touch_count() != 0 || cam.right_dragging() || cam.is_strafing()) {
        std::cerr << "FAIL [focus_lost_cleanup]\n";
        return 1;
    }
    // Further mouse move after focus lost must not stick or rotate.
    const float yaw_after_blur = cam.yaw();
    cam.on_mouse_move(80.0f, 40.0f);
    if (!approx(cam.yaw(), yaw_after_blur)) {
        std::cerr << "FAIL [no_stuck_drag_after_blur]\n";
        return 1;
    }

    std::cout << "camera_controller_test PASS\n";
    return 0;
}
