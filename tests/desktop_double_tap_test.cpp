#include "desktop_double_tap.hpp"
#include <stdexcept>
#include <iostream>

using waterengine::runner::desktop::DesktopDoubleTap;
void require(bool condition) { if (!condition) throw std::runtime_error("double tap regression failed"); }
int main() {
    constexpr uint16_t L=225,R=229, LP=512,RP=1024,E=2048;
    DesktopDoubleTap r;
    r.bindings[0]={L,LP,E};
    r.bindings[1]={R,RP,E};
    auto down=[&](uint16_t k,uint64_t t,bool rep=false,bool own=true){r.route(k,true,rep,own,t); return r.drain();};
    auto up=[&](uint16_t k,uint64_t t){r.route(k,false,false,true,t); require(!r.drain());};
    auto c=[&](uint16_t k,uint64_t t,uint64_t delta,uint16_t p) {
        r.reset(); require(down(k,t)==E); up(k,t+1); require(down(k,t+delta)==uint16_t(E|p)); up(k,t+delta);
    };
    c(L,0,18,LP); c(R,0,18,RP); c(R,10,19,0);
    r.reset(); require(down(L,0)==E); require(down(L,4,true)==0); require(down(L,5)==0); up(L,6);
    require(down(L,7)==uint16_t(E|LP)); up(L,8);
    r.reset(); require(down(L,0)==E); up(L,1); require(down(R,2)==E); up(R,3);
    require(down(L,4)==E); up(L,5); require(down(R,6)==E); up(R,7);
    r.reset(); require(down(L,0)==E); require(down(R,1)==E); up(R,2);
    require(down(R,3)==E); up(R,4); up(L,5); // overlapping other Shift never becomes a double
    r.reset(); require(down(R,0)==E); up(R,1); r.reset(); require(down(R,3)==E); up(R,4);
    r.reset(); require(down(L,0)==E); up(L,1); require(down(L,2,false,false)==0);
    require(down(L,3,true,true)==0); require(down(L,4)==E); up(L,5);
    r.reset(); r.route(L,true,false,true,10); r.route(L,false,false,true,10);
    r.route(L,true,false,true,10); require(r.drain()==uint16_t(E|LP)); require(r.drain()==0);
    r.reset(); require(down(7,0)==0); c(L,300,1,LP);
    std::cout<<"PASS left/right 18 inclusive, 19 reject, repeats, mixed/overlap, idle reset, same-step and consume once\n";
}
