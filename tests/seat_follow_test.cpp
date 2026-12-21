#include "waterengine/runner/seat_follow_surface.hpp"
#include <cmath>
#include <iostream>
using namespace waterengine::runner;
bool equal(double x,double y,double tol=1e-6) {return std::abs(x-y)<tol;}
int main() {
    SeatFollowConfig c;
    c.height=2.106; c.distance=5.5; c.min_distance=1.6; c.max_distance=16;
    c.shoulder=2.5; c.side=.78; c.arm=-.05; c.visual_yaw=-34; c.visual_pitch=-7; c.close_blend_distance=4.5;
    SeatFollowController ctrl;
    CameraPoint root{0,c.height,0};
    ctrl.reset(c,root,CameraPoint{0,0,-8});
    const auto a=ctrl.shot(c,root);
    if (!equal(a.distance,5.5) || !equal(a.rendered_yaw,-34.) || !equal(a.rendered_pitch,-7.) ||
        !equal(a.render_side,.78) || !equal(a.gameplay_yaw,0.)) return 1;
    auto w=ctrl.world_move(0,120), d=ctrl.world_move(120,0);
    if (!equal(w[0],0) || !equal(w[1],-120) || !equal(d[0],120) || !equal(d[1],0)) return 2;
    CameraPoint next{7,c.height,-5};
    const auto b=ctrl.shot(c,next);
    if (!equal(b.eye.x-a.eye.x,7) || !equal(b.eye.z-a.eye.z,-5)) return 3;
    for (unsigned i=0;i<60;++i) ctrl.update(c,root,CameraPoint{8,0,0},{.strafe=true});
    if (!equal(ctrl.shot(c,root).gameplay_yaw,0.)) return 4;
    for (unsigned i=0;i<60;++i) ctrl.update(c,root,CameraPoint{8,0,0},{});
    auto turned=ctrl.shot(c,root);
    if (!equal(turned.gameplay_yaw,90.,.25)) return 5;
    w=ctrl.world_move(0,120);d=ctrl.world_move(120,0);
    if (!equal(w[0],120.,.01) || !equal(d[1],120.,.01)) return 6;
    ctrl.update(c,root,CameraPoint{8,0,0},{.dx=30,.dy=18,.notches=90,.manual=true});
    const auto manual=ctrl.shot(c,root);
    if (!equal(manual.distance,4.) || !equal(manual.gameplay_yaw,turned.gameplay_yaw+6.)) return 7;
    for (unsigned i=0;i<30;++i) ctrl.update(c,root,CameraPoint{8,0,0},{});
    if (!equal(ctrl.shot(c,root).gameplay_yaw,manual.gameplay_yaw)) return 8;
    for (unsigned i=0;i<12;++i) ctrl.update(c,root,CameraPoint{8,0,0},{.notches=3});
    const auto close=ctrl.shot(c,root);
    if (!equal(close.distance,1.6) || !equal(close.render_side,.5)) return 9;
    ctrl.reset(c,root,CameraPoint{0,0,8});
    if (!equal(std::abs(ctrl.shot(c,root).gameplay_yaw),180.) || !equal(ctrl.shot(c,root).distance,5.5)) return 10;
    // Timed legacy lock still returns. In the opt-in policy, only real
    // local displacement or an accepted action can yield an observed angle.
    c.hold_manual_until_activity=true;
    const CameraPoint enemy{0,0,-8};
    ctrl.reset(c,root,enemy);
    ctrl.update(c,root,enemy,{.manual=true});
    if (ctrl.shot(c,root).observing) return 11; // pressing alone isn't a camera change
    ctrl.update(c,root,enemy,{.dx=150,.manual=true});
    for (unsigned i=0;i<180;++i) ctrl.update(c,root,CameraPoint{-3,0,-4},{});
    const auto held=ctrl.shot(c,root);
    if (!held.observing || !equal(held.gameplay_yaw,30.) || !equal(held.blend,1.)) return 12;
    const CameraPoint noise=root+CameraPoint{.001,0,0};
    ctrl.update(c,noise,enemy,{});
    if (!ctrl.shot(c,noise).observing) return 13;
    const CameraPoint moving=root+CameraPoint{.05,0,0};
    ctrl.update(c,moving,enemy,{});
    if (ctrl.shot(c,moving).observing || ctrl.shot(c,moving).blend>=1.) return 14;
    ctrl.update(c,moving,enemy,{.notches=1.});
    if (!ctrl.shot(c,moving).observing || !equal(ctrl.shot(c,moving).distance,5.)) return 15;
    ctrl.update(c,moving,enemy,{.local_action=true});
    const auto restored=ctrl.shot(c,moving);
    if (restored.observing || !equal(restored.distance,5.)) return 16;
    ctrl.reset(c,root,enemy);
    if (ctrl.shot(c,root).observing || !equal(ctrl.shot(c,root).distance,5.5)) return 17;
    for (unsigned i=0;i<16;++i) ctrl.update(c,root,enemy,{.dy=-350.,.manual=true});
    const auto under=ctrl.shot(c,root);
    if (!(under.eye.y<0.)) return 18;
    c.min_eye_y=.14;
    const auto above=ctrl.shot(c,root);
    if (!equal(above.eye.y,.14) || !equal(above.distance,under.distance) ||
        !equal(above.rendered_pitch,under.rendered_pitch) ||
        !equal(above.gameplay_yaw,under.gameplay_yaw) ||
        std::abs(above.eye.z)>=std::abs(under.eye.z)) return 19;
    for (unsigned i=0;i<30;++i) ctrl.update(c,root,enemy,{.dy=350.,.manual=true});
    c.max_eye_y=4.;
    if (!equal(ctrl.shot(c,root).eye.y,4.)) return 20;
    SeatRenderTrack render;
    render.push({CameraPoint{-2,0,0},CameraPoint{2,0,0}},10,true);
    render.push({CameraPoint{2,4,6},CameraPoint{2,0,0}},11,false);
    if (!equal(render.sample(0,.25).x,-1) || !equal(render.sample(0,.25).y,1) ||
        !equal(render.sample(1,.25).x,2)) return 21;
    render.push({CameraPoint{5,1,0},CameraPoint{8,2,0}},1,true);
    if (!equal(render.sample(0,0).x,5) || !equal(render.sample(1,0).x,8)) return 22;
    SeatFollowSurface surface;
    surface.ground_mask=128; surface.ceiling_mask=256;
    surface.world.colliders={{"ground",{{-250,-120,-250},{250,20,250}},128},
        {"upper_step",{{280,40,-250},{500,65,250}},128},
        {"decoration",{{-250,100,-250},{250,130,250}},1},
        {"roof",{{-250,350,-250},{250,400,250}},256}};
    SeatFollowShot shot{};
    shot.eye={1,-1,2};
    auto hit=correct_seat_surface(surface,{0,2,0},shot);
    if (!hit.ground || !hit.ceiling || !hit.moved || !equal(shot.eye.y,.34)) return 23;
    shot.eye={4,-2,2};hit=correct_seat_surface(surface,{4,2,0},shot);
    if (!hit.ground || hit.ceiling || !hit.moved || !equal(shot.eye.y,.79)) return 24;
    shot.eye={8,-1,2};hit=correct_seat_surface(surface,{8,2,0},shot);
    if (hit.ground || hit.ceiling || hit.moved || !equal(shot.eye.y,-1)) return 25;
    shot.eye={0,7,0};hit=correct_seat_surface(surface,{0,2,0},shot);
    if (!hit.moved || !equal(shot.eye.y,3.05)) return 26;
    ctrl.reset(c,root,enemy);
    ctrl.update(c,root,enemy,{.dx=30,.manual=true,.look_scale=.5});
    if (!equal(ctrl.shot(c,root).gameplay_yaw,3.)) return 27;
    ctrl.reset(c,root,enemy);
    ctrl.update(c,root,enemy,{.dy=-200,.manual=true});
    const auto before_release=ctrl.shot(c,root);
    ctrl.update(c,root,enemy,{});
    const auto after_release=ctrl.shot(c,root);
    // While the visual shoulder tilts slowly back, the user's yaw-space
    // pitch is not shrunk by the still-small mode blend on release.
    if (!after_release.observing || after_release.rendered_pitch-before_release.rendered_pitch>2.) return 28;
    c.zoom_enters_observation=false;
    c.invert_mouse_y=true;
    c.sensitivity=.15;
    c.max_look_delta=27;
    ctrl.reset(c,root,enemy);
    ctrl.update(c,root,enemy,{.notches=3.});
    for (unsigned i=0;i<24;++i) ctrl.update(c,root,enemy,{});
    const auto zoom=ctrl.shot(c,root);
    if (zoom.observing || !equal(zoom.distance,4.) ||
        !equal(zoom.blend,0.) || !(zoom.render_side<c.side)) return 29;
    ctrl.update(c,root,enemy,{.dx=20.,.manual=true});
    auto drag=ctrl.shot(c,root);
    if (!drag.observing || !equal(drag.gameplay_yaw,3.)) return 30;
    ctrl.update(c,root,enemy,{.dy=20.,.manual=true});
    const auto pitched=ctrl.shot(c,root);
    if (!(pitched.rendered_pitch<drag.rendered_pitch)) return 31;
    for (unsigned i=0;i<180;++i) ctrl.update(c,root,CameraPoint{-3,0,-4},{});
    drag=ctrl.shot(c,root);
    if (!drag.observing || !equal(drag.gameplay_yaw,3.) || !equal(drag.distance,4.)) return 32;
    ctrl.update(c,root,enemy,{.local_action=true});
    if (ctrl.shot(c,root).observing || !equal(ctrl.shot(c,root).distance,4.)) return 33;
    for (unsigned i=0;i<14;++i) ctrl.update(c,root,enemy,{.notches=100.});
    if (!equal(ctrl.shot(c,root).distance,1.6)) return 34;
    for (unsigned i=0;i<14;++i) ctrl.update(c,root,enemy,{.notches=-100.});
    if (!equal(ctrl.shot(c,root).distance,16.)) return 35;
    // Zoom advances its logical wheel target immediately but smooths
    // the rendered lens distance; movement/yaw and mode policy are the same.
    c.zoom_smooth_seconds=.100;
    ctrl.reset(c,root,enemy);
    auto old=ctrl.shot(c,root);
    ctrl.update(c,root,enemy,{.notches=2.});
    auto near=ctrl.shot(c,root);
    if (!(near.distance<old.distance && old.distance-near.distance<.16) ||
        !equal(near.gameplay_yaw,old.gameplay_yaw) || near.observing) return 36;
    for (unsigned i=0;i<60;++i) {
        ctrl.update(c,root,enemy,{});
        const auto step=ctrl.shot(c,root);
        if (step.distance>near.distance || step.distance<c.distance-1.) return 37;
        near=step;
    }
    if (!equal(near.distance,c.distance-1.)) return 38;
    ctrl.update(c,root,enemy,{.notches=-2.});
    if (!(ctrl.shot(c,root).distance>near.distance &&
        ctrl.shot(c,root).distance<near.distance+.16)) return 39;
    ctrl.reset(c,root,enemy);
    if (!equal(ctrl.shot(c,root).distance,c.distance)) return 40;
    c.keep_observation_on_melee=true;
    ctrl.update(c,root,enemy,{.dx=20.,.manual=true});
    auto still=ctrl.shot(c,root);
    for (int i=0;i<4;++i) {
        auto pos=root+CameraPoint{.10*(i+1),0,0};
        ctrl.update(c,pos,enemy,{.local_action=true,.local_melee=true});
        auto striking=ctrl.shot(c,pos);
        if (!striking.observing || !equal(striking.gameplay_yaw,still.gameplay_yaw) ||
            !equal(striking.distance,still.distance)) return 41;
    }
    ctrl.update(c,root+CameraPoint{.5,0,0},enemy,{});
    if (ctrl.shot(c,root).observing) return 42; // ordinary locomotion still releases.
    ctrl.update(c,root,enemy,{.dx=20.,.manual=true});
    ctrl.update(c,root,enemy,{.local_action=true}); 
    if (ctrl.shot(c,root).observing) return 43; // cast and guard unchanged.
    std::cout<<"SEAT_FOLLOW_OK\n";
}
