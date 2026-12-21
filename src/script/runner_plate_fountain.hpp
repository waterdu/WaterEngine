#pragma once
#include "waterengine/rendering/plate_fountain_math.hpp"
#include <vector>
#include <string>
namespace waterengine::runner {
namespace jets_math=waterengine::rendering::plate_fountain;
struct PlateFountain {
    std::vector<jets_math::Jet> jets;
    int reflection_percent=100,ripples_percent=100,droplets_percent=100;
};
template<class Value,class Object,class Fields,class Int,class String,class Fail>
PlateFountain parse_plate_fountain(const Value& value,const std::string& field,int level_mm,
    Object&& object,Fields&& fields,Int&& integer,String&& string,Fail&& fail){
    const auto require=[&](const auto& parent,const std::string& k,const char* n)->const Value&{
        const auto x=parent.find(n);
        if(x==parent.end())fail(k+"."+n,"missing required field");
        return x->second;
    };
    const auto& top=object(value,field);
    fields(top,field,{"schema","jets","reflection_percent","ripples_percent","droplets_percent"});
    if(string(require(top,field,"schema"),field+".schema")!="fountain-jet-v1")
        fail(field+".schema","expected fountain-jet-v1");
    PlateFountain f;
    f.reflection_percent=integer(top,"reflection_percent",field,100,0,100);
    f.ripples_percent=integer(top,"ripples_percent",field,100,0,100);
    f.droplets_percent=integer(top,"droplets_percent",field,100,0,100);
    const auto& list=require(top,field,"jets");
    if(!list.is_array()||list.as_array().empty()||list.as_array().size()>jets_math::max_jets)
        fail(field+".jets","expected one to five distinct jets");
    for(const auto& value:list.as_array()){
        const std::string k=field+".jets["+std::to_string(f.jets.size())+"]";
        const auto& a=object(value,k);
        fields(a,k,{"origin_mm","impact_mm","crown_mm","radius_mm","flight_ticks","seed","sides","slices",
                    "droplets","foam_percent","windows"});
        const auto pos=[&](const char* n)->jets_math::Vec{
            const auto& v=require(a,k,n);
            if(!v.is_array()||v.as_array().size()!=3)fail(k+"."+n,"expected [x,y,z] in source world millimetres");
            double c[3]{};
            for(unsigned i=0;i<3;++i){
                const auto& h=v.as_array()[i];
                if(!h.is_int()||h.as_int()<-1000000||h.as_int()>1000000)
                    fail(k+"."+n,"author bound is +/-1000 metres");
                c[i]=h.as_int()*.001;
            }
            return {c[0],c[1],c[2]};
        };
        const auto val=[&](const char* n,int lo,int hi){
            require(a,k,n);
            return integer(a,n,k,lo,lo,hi);
        };
        jets_math::Jet j;
        j.origin=pos("origin_mm");j.impact=pos("impact_mm");
        if(std::abs(j.impact.z-level_mm*.001)>.045)fail(k+".impact_mm","finish within 45 mm of this authored water height");
        if(j.origin.z<level_mm*.001+.075)fail(k+".origin_mm","spout must be >= 75 mm above this water");
        j.crown=.001*val("crown_mm",0,13000);
        j.radius=.001*val("radius_mm",12,700);
        j.flight=uint32_t(val("flight_ticks",6,420));
        j.seed=uint32_t(integer(a,"seed",k,41,0,65535));
        j.sides=uint8_t(integer(a,"sides",k,8,5,int(jets_math::max_sides)));
        j.slices=uint8_t(integer(a,"slices",k,28,8,int(jets_math::max_slices)));
        j.droplets=uint8_t(integer(a,"droplets",k,24,0,int(jets_math::max_drops_per_jet)));
        j.foam_percent=uint8_t(integer(a,"foam_percent",k,78,0,100));
        const auto& times=require(a,k,"windows");
        if(!times.is_array()||times.as_array().empty()||times.as_array().size()>jets_math::max_windows)
            fail(k+".windows","expected 1..4 non-overlapping ordered tick windows");
        for(const auto& v:times.as_array()){
            const auto row=k+".windows["+std::to_string(j.window_count)+"]";
            const auto& o=object(v,row);fields(o,row,{"begin_tick","end_tick"});
            require(o,row,"begin_tick");require(o,row,"end_tick");
            j.windows[j.window_count++]={uint32_t(integer(o,"begin_tick",row,0,0,jets_math::last_tick)),
                 uint32_t(integer(o,"end_tick",row,0,1,jets_math::last_tick))};
        }
        if(!jets_math::valid(j))fail(k,"jet tangent, trajectory, timing or mesh budget outside contract");
        f.jets.push_back(j);
    }
    return f;
}
} // namespace waterengine::runner
