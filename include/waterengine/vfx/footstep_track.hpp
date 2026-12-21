
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace waterengine::vfx::footsteps {
inline constexpr uint32_t max_tick=216000,dust_ticks=109,grass_ticks=80,stamp_ticks=480;
inline constexpr size_t max_events=4096,max_dust=2048,max_tramples=3,max_stamps=24;
enum class Shape:uint8_t { shoe,hoof };
enum Component:uint8_t { dust=1,grass=2,stamp=4,full=7 };
struct Event {
    uint32_t tick{},id{};
    std::array<int32_t,3> cm{};
    int32_t yaw_deg{};
    uint16_t strength{100};
    Shape shape{Shape::shoe};
    uint8_t components{full};
    int16_t pitch_deg{},roll_deg{}; // optional authored surface tilt for imprint orientation
    bool operator==(const Event&) const=default;
};
inline bool valid(const Event& event) {
    return event.id>0 && event.tick<=max_tick &&
           event.yaw_deg>=-360 && event.yaw_deg<=360 && event.pitch_deg>=-45 && event.pitch_deg<=45 &&
           event.roll_deg>=-45 && event.roll_deg<=45 && event.strength>0 && event.strength<=100 &&
           (event.shape==Shape::shoe || event.shape==Shape::hoof) &&
           event.components && !(event.components & ~full) &&
           std::all_of(event.cm.begin(),event.cm.end(),[](int32_t v){return v>=-100000&&v<=100000;});
}
inline bool valid(std::span<const Event> events) {
    if(events.size()>max_events)return false;
    for(size_t i=0;i<events.size();++i){
        const auto& e=events[i];
        if(!valid(e) || (i && (events[i-1].tick>e.tick ||
                              (events[i-1].tick==e.tick && events[i-1].id>=e.id))))return false;
    }
    return true;
}
inline std::span<const Event> window(std::span<const Event> list,uint32_t tick,uint32_t ttl) {
    if(!ttl || tick>max_tick)return {};
    const auto first=tick-(std::min(tick,ttl-1));
    const auto lo=std::lower_bound(list.begin(),list.end(),first,[](const Event& a,uint32_t k){return a.tick<k;});
    const auto hi=std::upper_bound(lo,list.end(),tick,[](uint32_t k,const Event& a){return k<a.tick;});
    return {lo,hi};
}
struct Dust { float x{},y{},z{}, radius_m{},alpha{}; bool operator==(const Dust&)const=default; };
inline uint32_t variation(uint32_t x){x^=x>>16; x*=0x7feb352du; x^=x>>15; x*=0x846ca68bu; return x^(x>>16);}
inline float uniform(uint32_t x){return float(variation(x)>>8)*(1.f/16777216.f);}
inline size_t dust_at(std::span<const Event> list,uint32_t tick,std::array<int,2> wind_cm_sec,std::span<Dust> out) {
    size_t n=0;
    if(out.empty())return n;
    out=out.first(std::min(out.size(),max_dust));
    auto live=window(list,tick,dust_ticks);
    for(auto k=live.rbegin();k!=live.rend();++k){
        if(!(k->components&dust))continue;
        const uint32_t age=tick-k->tick;
        const float time=float(age)/60.f;
        const float life=1.f-float(age)/float(dust_ticks);
        const float strength=.01f*float(k->strength);
        const unsigned particle_count=4u+(20u*k->strength)/100u;
        for(unsigned i=0;i<particle_count;++i){
            const uint32_t salt=k->id*207709u+k->tick*433u+i*1013u;
            const float a=uniform(salt)*6.28318530718f;
            const float v=.13f+.29f*uniform(salt+1);
            const float rise=.1f+.25f*uniform(salt+2);
            const float distance=.02f+v*time;
            out[n++]=Dust{.01f*float(k->cm[0])+std::cos(a)*distance+.01f*float(std::clamp(wind_cm_sec[0],-1000,1000))*time,
                .01f*float(k->cm[1])+.045f+rise*time/(1.f+.65f*time),
                .01f*float(k->cm[2])+std::sin(a)*distance+.01f*float(std::clamp(wind_cm_sec[1],-1000,1000))*time,
                .045f+.08f*uniform(salt+3)+time*(.14f+.11f*uniform(salt+4)),
                life*life*strength*(.105f+.23f*uniform(salt+5))};
            if(n==out.size())return n;
        }
    }
    return n;
}
struct Mark { Event event{}; uint32_t age{}; float amount{}; bool operator==(const Mark&)const=default; };
inline size_t marks_at(std::span<const Event> list,uint32_t tick,bool trample,std::span<Mark> out){
    size_t n=0;
    if(out.empty())return n;
    out=out.first(std::min(out.size(),trample?max_tramples:max_stamps));
    const auto ttl=trample?grass_ticks:stamp_ticks;
    auto live=window(list,tick,ttl);
    for(auto k=live.rbegin();k!=live.rend();++k){
        if(!(k->components&(trample?grass:stamp)))continue;
        const auto age=tick-k->tick;
        const float left=1.f-float(age)/float(ttl);
        const float fading=trample?left*(.5f+.5f*left):std::min(1.f,3.f*left);
        out[n++]={*k,age,.01f*float(k->strength)*fading};
        if(n==out.size())return n;
    }
    return n;
}
// Offline/authoring helper: build one contact table from authored phase markers and
// the same actor root path (does not infer foot locking / ground collision).
struct Root { uint32_t tick{}; std::array<int32_t,3> cm{}; int32_t yaw_deg{}; };
struct Contact { uint32_t at{}; std::array<int32_t,3> local_cm{}; uint16_t strength{100}; Shape shape{Shape::shoe}; uint8_t components{full}; };
inline int64_t floor_div(int64_t n,int64_t d){const auto q=n/d;return n<0&&n%d?q-1:q;}
inline std::optional<std::vector<Event>> compile(std::span<const Root> path,std::span<const Contact> markers,
                              uint32_t period,uint32_t rate_percent,int32_t phase,uint32_t first_id=1){
    if(path.size()<2||path.size()>4096||markers.empty()||markers.size()>16||
       period<4||period>3600||rate_percent<25||rate_percent>250||phase<-36000||phase>36000||
       !first_id || first_id>UINT32_MAX-max_events)return {};
    for(size_t i=0;i<path.size();++i){
        const auto& a=path[i];Event e{a.tick,first_id,a.cm,a.yaw_deg};
        if(!valid(e)||(i&&path[i-1].tick>=a.tick))return {};
    }
    for(size_t i=0;i<markers.size();++i){
        const auto& a=markers[i];Event e{a.at,first_id,a.local_cm,0,a.strength,a.shape,a.components};
        if(a.at>=period||!valid(e)||(i&&markers[i-1].at>=a.at))return {};
    }
    std::vector<Event> out;
    out.reserve(std::min(max_events,size_t(path.back().tick-path.front().tick)*markers.size()/period+1));
    size_t j=1;
    const int64_t period_scaled=int64_t(period)*100;
    for(uint32_t tick=path.front().tick;tick<=path.back().tick;++tick){
        while(j+1<path.size()&&tick>path[j].tick)++j;
        const auto& a=path[j-1];const auto& b=path[j];
        const int64_t t=(int64_t(tick)+phase)*rate_percent;
        for(const auto& m:markers){
            const int64_t since=t-int64_t(m.at)*100;
            if(floor_div(since,period_scaled)==floor_div(since-rate_percent,period_scaled))continue;
            if(out.size()==max_events)return {};
            const double f=double(tick-a.tick)/double(b.tick-a.tick);
            const float yaw=float(std::lerp(double(a.yaw_deg),double(b.yaw_deg),f));
            constexpr double radians=.01745329251994329577;
            const double c=std::cos(double(yaw)*radians),s=std::sin(double(yaw)*radians);
            const auto at=[&](size_t axis){return std::lerp(double(a.cm[axis]),double(b.cm[axis]),f);};
            Event e{tick,first_id+uint32_t(out.size()),{
                int32_t(std::lround(at(0)+c*m.local_cm[0]+s*m.local_cm[2])),
                int32_t(std::lround(at(1)+m.local_cm[1])),
                int32_t(std::lround(at(2)+c*m.local_cm[2]-s*m.local_cm[0]))},
                int32_t(std::lround(yaw)),m.strength,m.shape,m.components};
            if(!valid(e))return {};
            out.push_back(e);
        }
    }
    return out;
}
} // namespace waterengine::vfx::footsteps

