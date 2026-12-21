#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>

namespace waterengine::runner {

struct CameraPoint {
    double x=0,y=0,z=0;
    constexpr CameraPoint operator+(CameraPoint p) const { return {x+p.x,y+p.y,z+p.z}; }
    constexpr CameraPoint operator-(CameraPoint p) const { return {x-p.x,y-p.y,z-p.z}; }
    constexpr CameraPoint operator*(double s) const { return {x*s,y*s,z*s}; }
};
struct SeatFollowConfig {
    unsigned seat=1;
    double height=1.6, distance=5, min_distance=1.5, max_distance=18, near_clip=.1;
    double shoulder=1, side=.65, arm=0, free_shoulder=.5, free_side=.6, free_arm=0;
    double visual_yaw=0, visual_pitch=0, close_blend_distance=3, initial_pitch=0;
    double lock_freeze=1.5, lock_ramp_end=3, lock_speed=360, lock_smooth=.12, transition_speed=75;
    double sensitivity=.2, zoom_step=.5, max_notches=3, max_look_delta=400, grace=1.2, mode_blend=.35;
    double zoom_smooth_seconds=0.; // Optional visual distance only; legacy wheel snaps.
    double pitch_min=-25,pitch_max=45,free_pitch_min=-55,free_pitch_max=89;
    bool auto_lock=true;
    bool hold_manual_until_activity=false;
    bool keep_observation_on_melee=false; // Optional author policy; includes melee-driven root movement.
    bool zoom_enters_observation=true; // preserve the original opt-in policy by default
    bool invert_mouse_y=false;
    // World-space planes for authored flat spaces; opt-in, not map collision.
    std::optional<double> min_eye_y, max_eye_y;
};
struct SeatFollowInput {
    double dx=0, dy=0, notches=0;
    bool manual=false, strafe=false;
    // From accepted local simulation state, never raw attack/skill input.
    bool local_action=false;
    double look_scale=1.;
    bool local_melee=false; // Accepted native melee pose, not raw input or a cosmetic clip.
};
// Interpolate positions for rendering only; never feed them to input or simulation.
class SeatRenderTrack {
public:
    void push(std::array<CameraPoint,2> current,std::uint32_t tick,bool discontinuity) {
        if (discontinuity || !ready_ || tick<tick_ || tick-tick_>1) previous_=current;
        else if (tick!=tick_) previous_=current_;
        current_=current;tick_=tick;ready_=true;
    }
    CameraPoint sample(std::size_t seat,double alpha) const {
        return previous_[seat]+(current_[seat]-previous_[seat])*std::clamp(alpha,0.,1.);
    }
private:
    std::array<CameraPoint,2> previous_{},current_{};
    std::uint32_t tick_=0;
    bool ready_=false;
};
struct SeatFollowShot {
    CameraPoint eye,direction,up;
    double gameplay_yaw{}, rendered_yaw{}, rendered_pitch{}, distance{}, render_side{}, blend{};
    bool observing=false;
};

class SeatFollowController {
public:
    bool seeded() const noexcept { return ready_; }
    void reset() noexcept { *this={}; }
    // IEEE binary64 pi, identical to std::numbers::pi (unavailable in older NDKs).
    static constexpr double pi = 0x1.921fb54442d18p+1;
    static constexpr double rad(double degrees) { return degrees*pi/180.; }
    static constexpr double deg(double radians) { return radians*180./pi; }
    void reset(const SeatFollowConfig& c,CameraPoint root,std::optional<CameraPoint> target) {
        reset();
        if (target && std::hypot(target->x-root.x,target->z-root.z)>1e-6)
            yaw_=deg(std::atan2(target->x-root.x,root.z-target->z));
        zoom_target_=distance_=std::clamp(c.distance,c.min_distance,c.max_distance);
        pitch_=free_pitch_=battle_pitch_=std::clamp(c.initial_pitch,c.pitch_min,c.pitch_max);
        double t=close_blend(c);
        visual_yaw_=c.visual_yaw*t; visual_pitch_=c.visual_pitch*t;
        previous_root_=root;
        ready_=true;
    }
    void update(const SeatFollowConfig& c,CameraPoint root,std::optional<CameraPoint> target,
                SeatFollowInput input,double dt=1./60.) {
        if (!ready_) reset(c,root,target);
        if (!(dt>0) || !std::isfinite(dt)) return;
        dt=std::min(dt,.1);
        zoom_target_=std::clamp(zoom_target_-std::clamp(input.notches,-c.max_notches,c.max_notches)*c.zoom_step,
                                  c.min_distance,c.max_distance);
        if (c.zoom_smooth_seconds>0.) {
            distance_=std::lerp(distance_,zoom_target_,-std::expm1(-dt/c.zoom_smooth_seconds));
            if (std::abs(distance_-zoom_target_)<.001) distance_=zoom_target_;
            distance_=std::clamp(distance_,c.min_distance,c.max_distance);
        } else distance_=zoom_target_;
        const auto displacement=root-previous_root_;
        previous_root_=root;
        const bool moved=std::hypot(displacement.x,displacement.y,displacement.z) > .2*dt;
        const bool manual_change=(c.zoom_enters_observation && input.notches!=0.) ||
            (input.manual && (input.dx!=0. || input.dy!=0.));
        if (c.hold_manual_until_activity) {
            if (manual_change) {
                observing_=true;
                yaw_velocity_=0.;
            } else if (observing_ && (moved || input.local_action) && !(c.keep_observation_on_melee && input.local_melee)) {
                observing_=false;
                grace_=0.;
                yaw_velocity_=0.;
            }
        }
        const bool free=c.hold_manual_until_activity ? observing_ : input.manual;
        free_blend_=towards(free_blend_,free ? 1. : 0.,dt/std::max(.001,c.mode_blend));
        if (input.manual) {
            if (!c.hold_manual_until_activity) grace_=c.grace;
            const auto length=std::hypot(input.dx,input.dy);
            const auto scale=length>c.max_look_delta ? c.max_look_delta/length : 1.;
            yaw_=std::remainder(yaw_+input.dx*scale*c.sensitivity*input.look_scale,360.);
            pitch_=std::clamp(pitch_+input.dy*(c.invert_mouse_y?-1.:1.)*scale*c.sensitivity*input.look_scale,c.free_pitch_min,c.free_pitch_max);
            free_pitch_=pitch_;
        } else {
            grace_=std::max(0.,grace_-dt);
            // The observation owns its current pitch even when RMB was just
            // released partway through the blend. Only real activity returns it.
            pitch_=(c.hold_manual_until_activity && observing_) ? free_pitch_
                : std::lerp(battle_pitch_,free_pitch_,free_blend_);
            if (free_blend_==0.) pitch_=battle_pitch_=std::clamp(pitch_,c.pitch_min,c.pitch_max);
        }
        if (!input.manual && !observing_ && grace_==0. && c.auto_lock && !input.strafe && target) {
            const auto dx=target->x-root.x, dz=target->z-root.z, d=std::hypot(dx,dz);
            if (d>=c.lock_freeze) {
                const double cap=c.lock_speed*std::clamp((d-c.lock_freeze)/
                    std::max(.001,c.lock_ramp_end-c.lock_freeze),0.,1.);
                yaw_=damp_angle(yaw_,deg(std::atan2(dx,-dz)),yaw_velocity_,c.lock_smooth,cap,dt);
            } else yaw_velocity_=0;
        } else yaw_velocity_=0;
        const auto f=close_blend(c)*(1.-free_blend_);
        visual_yaw_=towards(visual_yaw_,c.visual_yaw*f,c.transition_speed*dt);
        visual_pitch_=towards(visual_pitch_,c.visual_pitch*f,c.transition_speed*dt);
    }
    SeatFollowShot shot(const SeatFollowConfig& c,CameraPoint root) const noexcept {
        const auto t=close_blend(c);
        const auto side=std::lerp(std::lerp(.5,c.side,t),c.free_side,free_blend_);
        const auto side_offset=std::lerp(c.shoulder,c.free_shoulder,free_blend_)*(2.*side-1.);
        const auto arm=std::lerp(c.arm,c.free_arm,free_blend_);
        const auto y=rad(yaw_+visual_yaw_), p=rad(pitch_+visual_pitch_);
        const CameraPoint right{std::cos(y),0,std::sin(y)};
        const CameraPoint forward{std::sin(y)*std::cos(p),-std::sin(p),-std::cos(y)*std::cos(p)};
        const CameraPoint up{std::sin(y)*std::sin(p),std::cos(p),-std::cos(y)*std::sin(p)};
        auto eye=root+right*side_offset+up*arm-forward*distance_;
        const auto slide_to_height=[&](double height) {
            const auto offset=eye-root;
            if (std::abs(offset.y)>1e-8) {
                const auto along=(height-root.y)/offset.y;
                if (along>=0. && along<=1.) eye=root+offset*along;
            }
            // At a pivot already outside its planes, retaining an invalid eye
            // height is less useful than a vertical clamp.
            eye.y=height;
        };
        if (c.min_eye_y && eye.y<*c.min_eye_y) slide_to_height(*c.min_eye_y);
        if (c.max_eye_y && eye.y>*c.max_eye_y) slide_to_height(*c.max_eye_y);
        return {eye,forward,up,yaw_,deg(y),deg(p),distance_,side,free_blend_,observing_};
    }
    // Positive side input means screen right; positive forward points in the
    // raw gameplay heading, never the visual shoulder-orbit yaw correction.
    std::array<double,2> world_move(double side,double forward) const noexcept {
        const auto y=rad(yaw_);
        return {side*std::cos(y)+forward*std::sin(y),side*std::sin(y)-forward*std::cos(y)};
    }
private:
    static double towards(double a,double b,double d) {
        return a+std::clamp(b-a,-d,d);
    }
    double close_blend(const SeatFollowConfig& c) const noexcept {
        return std::clamp((distance_-c.min_distance)/std::max(.001,c.close_blend_distance-c.min_distance),0.,1.);
    }
    static double damp_angle(double current,double goal,double& vel,double smooth,double speed,double dt) {
        const double displacement=std::remainder(goal-current,360.);
        const double target=current+displacement;
        const double omega=2./std::max(.001,smooth), x=omega*dt;
        const double decay=1./(1.+x+.48*x*x+.235*x*x*x);
        const double change=std::clamp(-displacement,-speed*smooth,speed*smooth);
        const double temp=(vel+omega*change)*dt;
        vel=(vel-omega*temp)*decay;
        const double result=(current-change)+(change+temp)*decay;
        if ((target>current)==(result>target)) { vel=0; return std::remainder(target,360.); }
        return std::remainder(result,360.);
    }
    double yaw_=0,pitch_=0,free_pitch_=0,battle_pitch_=0,distance_=0,zoom_target_=0,yaw_velocity_=0,grace_=0;
    double visual_yaw_=0,visual_pitch_=0,free_blend_=0;
    CameraPoint previous_root_{};
    bool ready_=false, observing_=false;
};
} // namespace waterengine::runner
