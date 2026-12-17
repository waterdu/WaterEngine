#include "runner_framing.hpp"

#include <iostream>
#include <numbers>

using namespace desktop::runner_framing;
using namespace filament::math;

bool fits_actual(const Input& in, const Shot& shot, const std::array<Envelope,2>& boxes) {
    const auto forward=normalize(in.focus-shot.eye);
    const auto right=normalize(cross(forward,double3{0,1,0}));
    const auto up=cross(right,forward);
    const auto k=std::tan(shot.vertical_fov_degrees*std::numbers::pi/360.0);
    for (const auto& b:boxes) {
        for (double x:{-b.half_width,b.half_width}) for (double y:{0.0,b.height})
            for (double z:{-b.half_depth,b.half_depth}) {
                const auto rel=b.feet+double3{x,y,z}-shot.eye;
                const auto depth=dot(forward,rel);
                if (depth<.049999 || std::abs(dot(right,rel))>k*in.aspect*depth*(1-in.horizontal_margin)+1e-6 ||
                    std::abs(dot(up,rel))>k*depth*(1-in.vertical_margin)+1e-6) return false;
            }
    }
    return true;
}

int main() {
    auto in = Input{{0,1.6,0},44,16.0/9,4.6,40,28,1,.32,.09,.12};
    std::array<Envelope,2> open{{{{-12,0,0},1.0,.7,3.1},{{12,0,0},1.3,.9,3.2}}};
    auto close=open; close[0].feet.x=-1.4; close[1].feet.x=1.4; close[0].height=4.1;
    auto game=fit(in,open), near=fit(in,close);
    if (!game.fits || !near.fits || !fits_actual(in,game,open) || !fits_actual(in,near,close) ||
        !(near.boom+3<game.boom) || game.vertical_fov_degrees!=44) return 1;

    in.room=12;
    const auto wall=fit(in,open);
    if (!wall.fits || wall.boom>12 || wall.vertical_fov_degrees<=44 || !fits_actual(in,wall,open)) return 2;

    in.side=-1;
    auto opposite=fit(in,open);
    if (!opposite.fits || opposite.eye.z>=in.focus.z || !fits_actual(in,opposite,open)) return 3;

    in.aspect=9.0/16;
    auto narrow=fit(in,open);
    if (narrow.fits || narrow.boom>in.room || narrow.vertical_fov_degrees>87) return 4;

    in.room=0;
    auto blocked=fit(in,open);
    if (blocked.fits || blocked.boom!=0 || !std::isfinite(blocked.eye.x) || blocked.eye.z!=in.focus.z) return 5;
    std::cout << "RUNNER_FRAMING_OK far=" << game.boom << " near=" << near.boom << " wall_fov=" << wall.vertical_fov_degrees << '\n';
}
