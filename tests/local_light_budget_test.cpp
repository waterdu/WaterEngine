#include "waterengine/runner/local_light_budget.hpp"
#include <iostream>
using namespace waterengine::runner;
using K=LocalLightKind;
int main() {
    auto req=[](bool ok,const char* name) {
        if (!ok) std::cerr<<"WE08_LIGHT_BUDGET_FAIL "<<name<<'\n';
        return ok;
    };
    bool ok=true;
    LocalLightBudget a(default_scene_local_lights,default_scene_local_shadow_faces);
    for(int i=0;i<4;++i)ok&=req(a.claim(K::point,false)==LocalLightAllocation{true,false,0},"legacy light changed");
    ok&=req(a.claim(K::spot,true)==LocalLightAllocation{} && a.remaining_faces()==7,"rejected light spends maps");
    LocalLightBudget b(9,7);
    ok&=req(b.claim(K::point,true)==LocalLightAllocation{true,true,6},"point cubemap expected");
    ok&=req(b.claim(K::spot,true)==LocalLightAllocation{true,true,1},"spot map expected");
    ok&=req(b.claim(K::point,true)==LocalLightAllocation{true,false,0},"shadows must downgrade to light");
    LocalLightBudget c(8,5);
    ok&=req(c.claim(K::point,true)==LocalLightAllocation{true,false,0} && c.remaining_faces()==5,"no partial point map");
    ok&=req(c.claim(K::spot,true)==LocalLightAllocation{true,true,1} && c.remaining_faces()==4,"free map leaked");
    LocalLightBudget d(1000,1000);
    ok&=req(d.remaining_lights()==16&&d.remaining_faces()==8,"hard ceiling safety");
    LocalLightBudget e(0,8);
    ok&=req(e.claim(K::spot,true)==LocalLightAllocation{} && e.remaining_faces()==8,"zero light budget");
    if(ok)std::cout<<"WE08_LIGHT_BUDGET_OK legacy_4 point_6 spot_1 order_stable no_partial_map\n";
    return ok?0:1;
}
