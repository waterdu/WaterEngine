#include "waterengine/runner/cinema_look.hpp"
#include "waterengine/ui/narration_cells.hpp"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <string>
int main(){
    namespace n=waterengine::ui::narration;
    using namespace waterengine::runner::cinema;
    const auto c=n::cells(L"A\u0301\U0001F469\u200D\U0001F3A8\r\n\u6625\u6C34\U0001F1E8\U0001F1F3",256);
    assert(c.size()==6&&c[0].length==2&&c[2].hard_break&&c[2].length==2);
    assert(c[1].length==(sizeof(wchar_t)==2?5:3));
    assert(c.back().length==(sizeof(wchar_t)==2?4:2));
    auto p=n::columns(c,2,3,3);
    assert(p.size()==5 && p[0].column==0 && p[1].row==1 && p[2].column==1 && p[2].highlighted);
    assert(!p[3].highlighted && p[4].column==2 && p[4].row==0);
    const auto huge=n::cells(std::wstring(9000,L'x'),2048);assert(huge.size()==2048);
    CameraSample camera;camera.eye={0,0,4};camera.target={0,0,0};camera.fov_deg=54;
    assert(apply_look(camera,{})==camera);
    auto right=apply_look(camera,{30,0,0,1});assert(right.target[0]>1.9f && right.eye==camera.eye);
    auto dr=apply_look(camera,{0,18,.44f,1.8f});assert(dr.target[1]>1.1f && dr.eye[0]>.4f && dr.fov_deg==30.f);
    auto edge=look_bounds({300,-180,7,10});
    assert(edge.yaw_deg==50 && edge.pitch_deg==-30 && edge.pan_m==2 && edge.zoom==2.5f);
    auto steep=apply_look(CameraSample{{0,0,0},{0,5,0}},{12,15,0,2});
    assert(length(diff(steep.target,steep.eye))>4.99f);
}
