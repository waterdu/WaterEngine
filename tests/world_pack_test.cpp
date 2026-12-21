#ifdef NDEBUG
#undef NDEBUG
#endif
#include "waterengine/runner/world_pack.hpp"
#include <array>
#include <cassert>
using namespace waterengine::runner::world_pack;
int main(){
    constexpr std::array<CatalogSlot,3> entries{{{7,0,2},{5,0,0},{2,1,0}}};
    static_assert(validate({},2,entries)==Failure::none);
    auto q=entries;q[2].role=7;
    assert(validate({},2,q)==Failure::duplicate_role);
    q=entries;q[2].chunk=2;assert(validate({},2,q)==Failure::invalid_chunk);
    q=entries;q[0].lod_companions=1;assert(validate({},2,q)==Failure::invalid_lod_pair);
    assert(validate({65,96,16},2,entries)==Failure::invalid_budget);
    assert(validate({},1,{})==Failure::invalid_total);
    assert(admit_asset(72*mib,24*mib,false,{})==Admission::start);
    assert(admit_asset(72*mib+1,24*mib,false,{})==Admission::defer);
    assert(admit_asset(0,24*mib,true,{})==Admission::defer);
    assert(admit_asset(0,24*mib+1,false,{})==Admission::reject);
    assert(admit_asset(0,19,false,{})==Admission::reject);
    assert(lod_chain({900,361,180}) && !lod_chain({900,361,362}));
    assert(identifier("river-east_3",24) && !identifier("../river",24));
}
