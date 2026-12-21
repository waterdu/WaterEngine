#include "waterengine/runner/cinema_timeline.hpp"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstdio>
using namespace waterengine::runner::cinema;
int main() {
    const ModelKey poses[]={{0,{0,1,2,270,0,0,1,0}},{60,{6,3,4,450,15,-10,2,120}},
        {120,{3,3,4,390,15,-10,2,0}}};
    assert(sample_model(poses,90,Curve::linear)[7]==60);
    const auto saved=sample_model(poses,30,Curve::hermite);
    assert(sample_model(poses,999,Curve::step)==poses[2].values);
    assert(sample_model(poses,30,Curve::hermite)==saved);
    assert(saved[0]>0&&saved[0]<6&&saved[3]>270&&saved[3]<450);

    const auto pose=[](float x,float fstop,float exposure) {
        CameraSample p;p.eye={x,2.f,6.f};p.target={x*.5f,.5f,1.f};
        p.fstop=fstop;p.focus_m=7.f-x*.4f;p.exposure_ev=exposure;return p;};
    const std::array a{CameraKey{0,pose(-2,2,-2)},CameraKey{50,pose(0,3,2)},CameraKey{100,pose(2,9,3)}};
    const std::array b{CameraKey{0,pose(4,2,0)},CameraKey{70,pose(9,5,2)},CameraKey{100,pose(8,8,3)}};
    const std::array c{CameraKey{0,pose(-5,1.5f,0)},CameraKey{80,pose(-9,2.5f,-1)}};
    const std::array shots{ShotView{0,100,0,InTransition::cut,Curve::hermite,true,a},
        ShotView{100,200,20,InTransition::match_move,Curve::hermite,true,b},
        ShotView{200,280,12,InTransition::fade_through_black,Curve::linear,false,c}};
    const std::array chapters{MarkerRange{0,100},MarkerRange{100,280}};
    const std::array phrases{MarkerRange{20,60},MarkerRange{140,168},MarkerRange{200,228}};
    auto t=[&](uint32_t value){return sample(shots,chapters,phrases,value,280);};
    assert(t(100).camera==a.back().pose&&t(100).shot==1);
    const auto blend=t(107), blended_stop=t(120);
    assert(blend.camera.eye[0]>2.f&&blend.camera.eye[0]<blended_stop.camera.eye[0]);
    assert(t(195).opacity_black>0.0f&&t(195).opacity_black<1.0f);
    assert(t(200).opacity_black==1.0f&&t(200).camera==c.front().pose);
    assert(t(213).opacity_black==0.0f&&!t(213).enabled_lens);
    assert(t(160).chapter==1&&t(160).phrase==1&&t(280).phrase==-1&&t(800).tick==280);
    const auto original=t(160); (void)t(19);(void)t(280);assert(t(160)==original);
    const auto framed=t(80).camera;assert(focus_from_point(framed,framed.target)>0.f);
    assert(focus_from_point(framed,{framed.eye[0],framed.eye[1],framed.eye[2]+3})==framed.focus_m);
    std::puts("CINEMA_SEEK_TRANSITIONS_CORE_OK");
}