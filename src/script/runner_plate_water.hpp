#pragma once
#include "waterengine/rendering/plate_water_math.hpp"
#include "runner_plate_fountain.hpp"
#include <array>
#include <cmath>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace waterengine::runner {
namespace plate_wet=waterengine::rendering::plate_water;
struct PlateWater {
    std::filesystem::path surface_mask_z,bottom_color,bottom_z;
    // Q20 camera-to-original-world columns; source world uses Z up.
    std::array<int,12> camera_q20{};
    int level_mm{}, bend_percent=78, absorption_percent=58, reflection_percent=92,
        glint_percent=32,caustic_percent=22;
    std::array<int,3> tint_rgb{15,43,33}; // explicitly linear RGB bytes, not a display hex
    std::vector<plate_wet::Ripple> ripples;
    std::optional<plate_wet::Pond> school;
    unsigned fish_count{},school_seed{};
    std::optional<PlateFountain> fountain;
};
template<class Value,class Object,class Fields,class Int,class String,class Fail,class Sibling>
PlateWater parse_plate_water(const Value& v,const std::filesystem::path& descriptor,const std::string& k,
                             Object&& object,Fields&& fields,Int&& number,String&& string,Fail&& fail,Sibling&& sibling) {
    const auto required=[&](const auto& o,const std::string& path,const char* name)->const Value&{
        const auto x=o.find(name);
        if(x==o.end())fail(path+"."+name,"missing field");
        return x->second;
    };
    const auto& a=object(v,k);
    fields(a,k,{"schema","surface_mask_z","bottom_color","bottom_z","source_camera_q20","level_mm",
        "bend_percent","absorption_percent","reflection_percent","glint_percent","caustic_percent","tint_linear_rgb8",
        "ripples","school","fountain"});
    if(string(required(a,k,"schema"),k+".schema")!="water-surface-v2")
        fail(k+".schema","expected water-surface-v2");
    const auto img=[&](const char* name){
        return sibling(descriptor,string(required(a,k,name),k+"."+name),k+"."+name,".png");
    };
    PlateWater w;
    w.surface_mask_z=img("surface_mask_z");w.bottom_color=img("bottom_color");w.bottom_z=img("bottom_z");
    if(w.surface_mask_z==w.bottom_z||w.surface_mask_z==w.bottom_color||w.bottom_z==w.bottom_color)
        fail(k,"water mask, bottom depth and bottom color paths must be distinct");
    constexpr int q=1048576;
    const auto& m=required(a,k,"source_camera_q20");
    if(!m.is_array()||m.as_array().size()!=12)fail(k+".source_camera_q20","expected twelve Q20 integers in column order");
    for(unsigned i=0;i<w.camera_q20.size();++i){
        const auto& elem=m.as_array()[i];
        const int64_t lim=i<9?q+1:1000LL*q;
        if(!elem.is_int()||elem.as_int()<-lim||elem.as_int()>lim)
            fail(k+".source_camera_q20","basis components must be [-1,1]; eye coordinates within +/-1000 metres");
        w.camera_q20[i]=int(elem.as_int());
    }
    const auto dot=[&](int x,int y){
        double n=0;
        for(int i=0;i<3;i++)n+=double(w.camera_q20[x+i])*double(w.camera_q20[y+i])/(double(q)*q);
        return n;
    };
    const auto close=[](double a,double b){return std::abs(a-b)<.0004;};
    const auto& x=w.camera_q20;
    const double det=(double(x[0])*(double(x[4])*x[8]-double(x[5])*x[7])+
        double(x[1])*(double(x[5])*x[6]-double(x[3])*x[8])+double(x[2])*(double(x[3])*x[7]-double(x[4])*x[6]))/(double(q)*q*q);
    if(!close(dot(0,0),1)||!close(dot(3,3),1)||!close(dot(6,6),1)||
        !close(dot(0,3),0)||!close(dot(0,6),0)||!close(dot(3,6),0)||!close(det,1))
        fail(k+".source_camera_q20","camera must have a normalized orthogonal, right-handed basis");
    if(a.find("level_mm")==a.end())fail(k+".level_mm","missing field");
    w.level_mm=number(a,"level_mm",k,0,-1000000,1000000);
    if(double(w.camera_q20[11])/q-w.level_mm*.001<.10)
        fail(k+".level_mm","reference camera must be at least 0.10 m above water");
    if(double(w.camera_q20[8])/q<.085)
        fail(k+".source_camera_q20","reference camera must face sufficiently down onto the plane");
    w.bend_percent=number(a,"bend_percent",k,78,0,100);
    w.absorption_percent=number(a,"absorption_percent",k,58,2,200);
    w.reflection_percent=number(a,"reflection_percent",k,92,0,150);
    w.glint_percent=number(a,"glint_percent",k,32,0,200);
    w.caustic_percent=number(a,"caustic_percent",k,22,0,150);
    if(const auto tx=a.find("tint_linear_rgb8");tx!=a.end()){
        const auto& rgba=tx->second;
        if(!rgba.is_array()||rgba.as_array().size()!=3)fail(k+".tint_linear_rgb8","expected three bytes");
        for(int i=0;i<3;i++){
            const auto& c=rgba.as_array()[i];
            if(!c.is_int()||c.as_int()<0||c.as_int()>255)fail(k+".tint_linear_rgb8","expected linear RGB values in [0,255]");
            w.tint_rgb[i]=int(c.as_int());
        }
    }
    if(const auto r=a.find("ripples");r!=a.end()){
        if(!r->second.is_array()||r->second.as_array().size()>plate_wet::max_ripples)
            fail(k+".ripples","expected at most eight independent tick-timed sources");
        for(const auto& val:r->second.as_array()){
            const auto key=k+".ripples["+std::to_string(w.ripples.size())+"]";
            const auto& i=object(val,key);
            fields(i,key,{"x_mm","y_mm","start_tick","life_ticks","speed_mm_s","width_mm","strength_percent"});
            for(const auto f:{"x_mm","y_mm","start_tick","life_ticks","speed_mm_s","width_mm","strength_percent"})
                if(i.find(f)==i.end())fail(key+"."+f,"missing field");
            plate_wet::Ripple ripple{{number(i,"x_mm",key,0,-4000000,4000000)*.001,
                number(i,"y_mm",key,0,-4000000,4000000)*.001},
                uint32_t(number(i,"start_tick",key,0,0,216000)),uint32_t(number(i,"life_ticks",key,0,2,3600)),
                number(i,"speed_mm_s",key,0,10,40000)*.001,number(i,"width_mm",key,0,20,5000)*.001,
                number(i,"strength_percent",key,0,0,100)*.01};
            if(!plate_wet::valid(ripple))fail(key,"ripple exceeds frame or physical guard");
            w.ripples.push_back(ripple);
        }
    }
    if(const auto sx=a.find("school");sx!=a.end()){
        const auto key=k+".school";
        const auto& s=object(sx->second,key);
        fields(s,key,{"bounds_xy_mm","bed_height_mm","count","seed"});
        const auto& bounds=required(s,key,"bounds_xy_mm");
        if(!bounds.is_array()||bounds.as_array().size()!=4)
            fail(key+".bounds_xy_mm","expected [min_column_x, max_column_x, min_row_y, max_row_y]");
        double b[4]{};
        for(int i=0;i<4;i++){
            const auto& item=bounds.as_array()[i];
            if(!item.is_int()||item.as_int()<-4000000||item.as_int()>4000000)
                fail(key+".bounds_xy_mm","expected bounds in millimetres within [-4000000,+4000000]");
            b[i]=item.as_int()*.001;
        }
        if(s.find("bed_height_mm")==s.end())fail(key+".bed_height_mm","missing field");
        const double bed=number(s,"bed_height_mm",key,0,-1000000,1000000)*.001;
        w.school=plate_wet::Pond{b[0],b[1],b[2],b[3],w.level_mm*.001,bed};
        if(!plate_wet::valid(*w.school))fail(key,"school bounds or depth interval outside supported extent");
        w.fish_count=unsigned(number(s,"count",key,10,1,int(plate_wet::max_school)));
        w.school_seed=unsigned(number(s,"seed",key,93,0,65535));
    }
    if(const auto j=a.find("fountain");j!=a.end())
        w.fountain=parse_plate_fountain(j->second,k+".fountain",w.level_mm,object,fields,number,string,fail);
    return w;
}
} // namespace waterengine::runner
