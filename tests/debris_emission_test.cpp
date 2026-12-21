#include "waterengine/vfx/debris_emission.hpp"
#include <array>
#include <iostream>
#include <limits>
using namespace waterengine::vfx;

int main() {
    auto e=DebrisEmission{true,927355,6144,20,25,300,180,540,4};
    std::array<DebrisInitial,max_debris_particles> a{},b{};
    const DebrisInitial untouched{{9.f,8.f,7.f,6.f},{},{}}; a[0]=untouched;b[0]=untouched;
    auto reject=[&](const char* what){std::cerr<<"WE06 debris core: "<<what<<'\n';return 1;};
    auto off=e; off.enabled=false;
    if(write_debris_initial(off,a)!=0 || a[0]!=untouched || debris_draw_span(off,200).count) return reject("off wrote or submitted");
    if(write_debris_initial(e,std::span<DebrisInitial>(a).first(20)) || a[0]!=untouched) return reject("short buffer changed");
    if(write_debris_initial(e,a)!=e.count || write_debris_initial(e,b)!=e.count || a!=b) return reject("not repeatable");
    auto other=e; other.seed+=1;
    if(debris_initial(other,9)==debris_initial(e,9)) return reject("seed was ignored");
    if(debris_draw_span(e,19).count || debris_draw_span(e,45).count!=6144 ||
       debris_draw_span(e,345).count || debris_draw_span(e,std::numeric_limits<uint64_t>::max()).count) return reject("burst lifetime");
    for(uint32_t n: {1u,7u,5001u,8192u}) for(uint32_t spread: {0u,1u,25u,600u}) {
        e.count=n;e.spread_ticks=spread;e.lifetime_ticks=37;
        for(uint32_t t=0;t<=e.spread_ticks+e.lifetime_ticks+2;++t){
            const auto d=debris_draw_span(e,e.start_tick+t);
            auto nlive=0u,first=0u;
            for(uint32_t i=0;i<e.count;++i) {
                const uint32_t birth=debris_birth(e,i);
                if(t>=birth && t-birth<e.lifetime_ticks){if(!nlive)first=i;++nlive;}
            }
            if(d.first!=first || d.count!=nlive) return reject("closed interval disagrees with exhaustive births");
        }
    }
    e.count=max_debris_particles+1;
    if(write_debris_initial(e,a)||debris_draw_span(e,41).count) return reject("budget invalid emitted");
    std::cout << "WE06_DEBRIS_CORE_OK repeat=6144 closed_span=checked disabled_writes=0\n";
    return 0;
}
