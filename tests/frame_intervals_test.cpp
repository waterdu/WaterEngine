#include "../src/desktop/frame_rate.hpp"
#include <cmath>
int main() {
    desktop::FrameIntervals f;
    constexpr std::int64_t unit=1'000'000;
    auto close=[](double a,double b){return std::abs(a-b)<0.001;};
    for(unsigned i=1;i<=8;++i)f.add(i,i*16*unit,100*unit);
    if(f.summary(100*unit).samples)return 1;
    f.add(8,400*unit,100*unit);
    f.add(9,-1,100*unit);
    f.add(9,8*16*unit+40*unit,100*unit);
    auto s=f.summary(100*unit);
    if(s.samples!=8 || !close(s.fps,8000.0/152.0) || !close(s.p95_ms,40) || !close(s.worst_ms,40))return 2;
    if(f.summary(1701*unit).samples)return 3;
    f.reset();
    if(f.summary(100*unit).samples)return 4;
    for(unsigned i=1;i<=260;++i)f.add(i,i*10*unit,3000*unit);
    s=f.summary(3000*unit);
    if(s.samples!=120 || !close(s.fps,100) || !close(s.p95_ms,10) || !close(s.worst_ms,10))return 5;
    if (!close(f.recent_rate(3000*unit),100)) return 6;
    if (f.recent_rate(4700*unit)!=0) return 7;
    f.reset();
    for(unsigned i=1;i<=10;++i) f.add(i,i*40*unit,i*40*unit);
    if (f.recent_rate(400*unit)!=0) return 8;
    for(unsigned i=11;i<=24;++i) f.add(i,400*unit+(i-10)*80*unit,400*unit+(i-10)*80*unit);
    if (!close(f.recent_rate(1520*unit),12.5)) return 9;
    return 0;
}