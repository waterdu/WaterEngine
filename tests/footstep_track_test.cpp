
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "waterengine/vfx/footstep_track.hpp"
#include <array>
#include <cassert>
#include <cmath>
#include <type_traits>
using namespace waterengine::vfx::footsteps;

int main(){
    const std::array path{Root{0,{0,0,0},0},Root{120,{0,0,360},0}};
    const std::array tags{Contact{0,{-18,0,12},82,Shape::shoe,full},
                          Contact{30,{18,0,12},83,Shape::shoe,full}};
    const auto out=compile(path,tags,60,100,0);
    assert(out&&valid(*out)&&out->size()==5);
    for(size_t i=0;i<out->size();++i){
        const auto& e=(*out)[i];
        assert(e.tick==30*i&&e.id==i+1&&e.cm[2]==int32_t(90*i+12));
        assert(e.cm[0]==(i%2==0?-18:18));
    }
    const auto faster=compile(path,tags,60,200,-13,72);
    assert(faster&&faster->front().tick==13&&faster->front().id==72);
    const auto bad_rate=compile(path,tags,60,251,0);
    assert(!bad_rate);
    const std::array unknown{Contact{60,{0,0,0},100,Shape::shoe,full}};
    assert(!compile(path,unknown,60,100,0));
    const std::array reversed{Root{120,{0,0,360},0},Root{0,{0,0,0},0}};
    assert(!compile(reversed,tags,60,100,0));
    const std::array step{Event{80,1,{100,0,200},87,100,Shape::hoof,full}};
    std::array<Dust,2048> a{},b{};
    assert(dust_at(step,79,{27,-14},a)==0);
    assert(dust_at(step,80,{27,-14},a)==24);
    assert(dust_at(step,85,{27,-14},a)==24);
    dust_at(step,150,{27,-14},b);
    assert(dust_at(step,85,{27,-14},b)==24);
    for(size_t i=0;i<24;++i)assert(a[i]==b[i]&&a[i].y>0&&a[i].alpha>0);
    assert(dust_at(step,80+dust_ticks-1,{27,-14},a)==24);
    assert(dust_at(step,80+dust_ticks,{27,-14},a)==0);
    std::array<Mark,32> marks{}, again{};
    assert(marks_at(*out,120,true,marks)==3);
    assert(marks[0].event.id==5&&marks[0].age==0);
    assert(marks[1].event.id==4&&marks[1].amount<marks[0].amount);
    marks_at(*out,240,true,again);
    assert(marks_at(*out,120,true,again)==3);
    for(size_t i=0;i<3;++i)assert(marks[i]==again[i]);
    assert(marks_at(step,80+grass_ticks,true,marks)==0);
    assert(marks_at(step,80+grass_ticks,false,marks)==1);
    assert(marks_at(step,80+stamp_ticks,false,marks)==0);
    const std::array flags{Event{0,1,{0,0,0},0,20,Shape::shoe,stamp}};
    assert(dust_at(flags,2,{0,0},a)==0&&marks_at(flags,2,true,marks)==0&&marks_at(flags,2,false,marks)==1);
    std::vector<Event> stress;
    for(unsigned i=1;i<=100;++i)stress.push_back(Event{40,i,{int(i),0,0},0,100,Shape::hoof,full});
    assert(valid(stress));
    assert(dust_at(stress,41,{0,0},a)==max_dust);
    assert(marks_at(stress,41,false,marks)==max_stamps);
    assert(marks[0].event.id==100&&marks[23].event.id==77);
    stress[12].id=stress[11].id;
    assert(!valid(stress));
}

