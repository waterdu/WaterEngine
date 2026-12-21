#pragma once
#include "waterengine/runner/cinema_timeline.hpp"
#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace waterengine::runner {
struct CinemaShow {
    static constexpr std::size_t max_shots=16;
    struct Shot {
        uint32_t start{},end{},in_ticks{};
        cinema::InTransition transition=cinema::InTransition::cut;
        cinema::Curve curve=cinema::Curve::hermite;
        bool depth_of_field=true;
        std::vector<cinema::CameraKey> keys;
        cinema::ShotView view()const{
            return {start,end,in_ticks,transition,curve,depth_of_field,keys};
        }
    };
    struct ModelTrack {
        uint32_t slot{};
        cinema::Curve curve=cinema::Curve::hermite;
        std::string clip;
        std::vector<cinema::ModelKey> keys;
    };
    uint32_t duration{};
    int world_far_m=400;
    std::vector<Shot> shots;
    std::vector<ModelTrack> models;
    std::vector<cinema::MarkerRange> chapters,phrases;
    std::vector<std::string> chapter_ids,phrase_ids;
    cinema::TimelineSample at(uint32_t tick)const{
        std::array<cinema::ShotView,max_shots> views{};
        for(std::size_t i=0;i<shots.size();++i)views[i]=shots[i].view();
        return cinema::sample({views.data(),shots.size()},chapters,phrases,tick,duration);
    }
};

template<class Value,class Obj,class Fields,class Integer,class Boolean,class String,class Fail>
CinemaShow parse_cinema_show(const Value& value,const std::string& key,const Obj& object,
        const Fields& fields,const Integer& integer,const Boolean& boolean,const String& text,const Fail& fail,
        bool advanced_world=false) {
    using namespace cinema;
    const auto& v=object(value,key);
    fields(v,key,{"duration_ticks","shots","chapters","phrases","model_tracks","world_far_m"});
    CinemaShow show;
    if(v.contains("world_far_m")){
        if(!advanced_world)fail(key+".world_far_m","requires a configured painted card world or cloud sea");
        show.world_far_m=integer(v,"world_far_m",key,400,400,18000);
    }
    const auto coordinate_limit=show.world_far_m<=400?40000:1800000;
    if(!v.contains("duration_ticks"))fail(key+".duration_ticks","required");
    show.duration=uint32_t(integer(v,"duration_ticks",key,1,1,216000));
    const auto shot_it=v.find("shots");
    if(shot_it==v.end()||!shot_it->second.is_array()||shot_it->second.as_array().empty()||
       shot_it->second.as_array().size()>CinemaShow::max_shots)
        fail(key+".shots","expected 1..16 contiguous shots");
    for(const auto& raw:shot_it->second.as_array()){
        const auto p=key+".shots["+std::to_string(show.shots.size())+"]";
        const auto& src=object(raw,p);
        fields(src,p,{"start_tick","end_tick","in_ticks","transition","curve","dof","keys"});
        const uint32_t start=show.shots.empty()?0:show.shots.back().end;
        if(!src.contains("end_tick") || start>=show.duration)fail(p+".end_tick","required end within timeline");
        CinemaShow::Shot shot;
        shot.start=uint32_t(integer(src,"start_tick",p,int(start),0,int(show.duration)-1));
        shot.end=uint32_t(integer(src,"end_tick",p,int(show.duration),int(start)+1,int(show.duration)));
        if(shot.start!=start)fail(p+".start_tick","shots must be adjacent and start at 0");
        shot.in_ticks=uint32_t(integer(src,"in_ticks",p,0,0,int(std::min(120u,shot.end-shot.start))));
        shot.depth_of_field=boolean(src,"dof",p,true);
        if(const auto it=src.find("transition");it!=src.end()){
            const auto mode=text(it->second,p+".transition");
            if(mode=="blend")shot.transition=InTransition::match_move;
            else if(mode=="fade")shot.transition=InTransition::fade_through_black;
            else if(mode!="cut")fail(p+".transition","expected cut, blend or fade");
        }
        if((shot.transition==InTransition::cut)!=(shot.in_ticks==0u) ||
           (show.shots.empty()&&shot.in_ticks))fail(p+".in_ticks","cut and first shot require 0; blend/fade require a duration");
        if(const auto it=src.find("curve");it!=src.end()){
            const auto curve=text(it->second,p+".curve");
            if(curve=="step")shot.curve=Curve::step;
            else if(curve=="linear")shot.curve=Curve::linear;
            else if(curve!="hermite")fail(p+".curve","expected step, linear or hermite");
        }
        const auto keys=src.find("keys");
        if(keys==src.end()||!keys->second.is_array()||keys->second.as_array().empty()||keys->second.as_array().size()>64)
            fail(p+".keys","expected 1..64 ordered camera keys");
        const int length=int(shot.end-shot.start);
        for(const auto& raw_key:keys->second.as_array()){
            const auto q=p+".keys["+std::to_string(shot.keys.size())+"]";const auto& settings=object(raw_key,q);
            fields(settings,q,{"tick","eye_cm","target_cm","fov_degrees","focal_mm","fstop_x10","focus_cm","shutter_degrees","exposure_tenths_ev","roll_tenths_degrees"});
            if(!settings.contains("tick"))fail(q+".tick","required");
            CameraKey f;f.tick=uint32_t(integer(settings,"tick",q,0,0,length));
            if(shot.keys.empty()?f.tick!=0u:f.tick<=shot.keys.back().tick)
                fail(q+".tick","first key is tick 0; following keys must increase");
            const auto xyz=[&](const char* name){
                const auto it=settings.find(name);
                if(it==settings.end()||!it->second.is_array()||it->second.as_array().size()!=3)
                    fail(q+"."+name,"requires three world coordinates in centimetres");
                Vector3 xyz{};
                for(unsigned j=0;j<3;++j){
                    const auto& val=it->second.as_array()[j];
                    if(!val.is_int()||val.as_int()<-coordinate_limit||val.as_int()>coordinate_limit)
                        fail(q+"."+name,show.world_far_m<=400?"expected coordinate -40000..40000 cm":"expected coordinate -1800000..1800000 cm");
                    xyz[j]=val.as_int()*.01f;
                }
                return xyz;
            };
            f.pose.eye=xyz("eye_cm");f.pose.target=xyz("target_cm");
            if(f.pose.eye==f.pose.target)fail(q+".target_cm","cannot coincide with the eye");
            f.pose.focal_mm=float(integer(settings,"focal_mm",q,28,12,300));
            const float lens_fov=2.f*std::atan(12.f/f.pose.focal_mm)*57.2957795131f;
            f.pose.fov_deg=settings.contains("fov_degrees")?
                float(integer(settings,"fov_degrees",q,50,18,90)):std::clamp(lens_fov,18.f,90.f);
            f.pose.fstop=.1f*integer(settings,"fstop_x10",q,56,8,320);
            f.pose.focus_m=.01f*integer(settings,"focus_cm",q,400,5,39900);
            f.pose.shutter_deg=float(integer(settings,"shutter_degrees",q,180,1,360));
            f.pose.exposure_ev=.1f*integer(settings,"exposure_tenths_ev",q,0,-20,40);
            f.pose.roll_deg=.1f*integer(settings,"roll_tenths_degrees",q,0,-180,180);
            shot.keys.push_back(f);
        }
        if(shot.keys.size()>1&&shot.keys.back().tick!=uint32_t(length))
            fail(p+".keys","moving shots require a key at the end");
        show.shots.push_back(std::move(shot));
    }
    if(show.shots.back().end!=show.duration)fail(key+".shots","last shot must end at duration_ticks");
    const auto marks=[&](const char* name,auto& dest,auto& ids,unsigned max){
        const auto it=v.find(name); if(it==v.end())return;
        const auto p=key+"."+name;
        if(!it->second.is_array()||it->second.as_array().size()>max)fail(p,"invalid marker count");
        for(const auto& item:it->second.as_array()){
            const auto q=p+"["+std::to_string(ids.size())+"]";const auto& src=object(item,q);
            fields(src,q,{"id","start_tick","end_tick"});
            const auto id=src.find("id");
            if(id==src.end()||!src.contains("start_tick")||!src.contains("end_tick"))fail(q,"id and ticks required");
            const auto name=text(id->second,q+".id");const std::string slug(name);
            if(slug.empty()||slug.size()>32||slug.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-")!=slug.npos||
              std::find(ids.begin(),ids.end(),slug)!=ids.end())fail(q+".id","expected unique safe marker ID");
            const auto begin=uint32_t(integer(src,"start_tick",q,0,0,int(show.duration)-1));
            const auto end=uint32_t(integer(src,"end_tick",q,int(show.duration),int(begin)+1,int(show.duration)));
            if(!dest.empty()&&begin<dest.back().end)fail(q,"marker ranges must be sorted and nonoverlapping");
            dest.push_back({begin,end});ids.push_back(slug);
        }
    };
    marks("chapters",show.chapters,show.chapter_ids,32);
    marks("phrases",show.phrases,show.phrase_ids,128);
    if(const auto it=v.find("model_tracks");it!=v.end()){
        const auto path=key+".model_tracks";
        if(!it->second.is_array()||it->second.as_array().size()>12)fail(path,"expected <= 12 model tracks");
        for(const auto& item:it->second.as_array()){
            const auto p=path+"["+std::to_string(show.models.size())+"]";
            const auto& o=object(item,p);
            fields(o,p,{"slot","curve","clip","keys"});
            if(!o.contains("slot"))fail(p+".slot","required authored scene_model ID");
            CinemaShow::ModelTrack model;
            model.slot=uint32_t(integer(o,"slot",p,1,1,65535));
            if(std::any_of(show.models.begin(),show.models.end(),[&](const auto& q){return q.slot==model.slot;}))
                fail(p+".slot","duplicate model track slot");
            if(const auto mode=o.find("curve");mode!=o.end()){
                const auto value=text(mode->second,p+".curve");
                if(value=="step")model.curve=Curve::step;
                else if(value=="linear")model.curve=Curve::linear;
                else if(value!="hermite")fail(p+".curve","expected step, linear or hermite");
            }
            if(const auto c=o.find("clip");c!=o.end()){
                model.clip=std::string(text(c->second,p+".clip"));
                if(model.clip.empty()||model.clip.size()>96)fail(p+".clip","expected 1..96-byte clip name");
            }
            const auto keys=o.find("keys");
            if(keys==o.end()||!keys->second.is_array()||keys->second.as_array().empty()||keys->second.as_array().size()>64)
                fail(p+".keys","expected 1..64 ordered model keys");
            for(const auto& raw:keys->second.as_array()){
                const auto q=p+".keys["+std::to_string(model.keys.size())+"]";
                const auto& k=object(raw,q);
                fields(k,q,{"tick","position_cm","rotation_degrees","scale_percent","clip_tick"});
                if(!k.contains("tick")||!k.contains("position_cm")||(!model.clip.empty()&&!k.contains("clip_tick"))||
                      (model.clip.empty()&&k.contains("clip_tick")))
                    fail(q,"tick, position_cm, and clip_tick iff clip is set");
                ModelKey frame;
                frame.tick=uint32_t(integer(k,"tick",q,0,0,int(show.duration)));
                if(model.keys.empty()?frame.tick!=0u:frame.tick<=model.keys.back().tick)
                    fail(q+".tick","first key is tick 0; following keys must increase");
                const auto triple=[&](const char* name,std::size_t index,int cap,float unit){
                    const auto t=k.find(name);
                    if(t==k.end())return;
                    if(!t->second.is_array()||t->second.as_array().size()!=3)fail(q+"."+name,"expected three integers");
                    for(std::size_t i=0;i<3;++i){
                        const auto& e=t->second.as_array()[i];
                        if(!e.is_int()||e.as_int()<-cap||e.as_int()>cap)fail(q+"."+name,"vector component out of range");
                        frame.values[index+i]=e.as_int()*unit;
                    }
                };
                triple("position_cm",0,50000,.01f);
                triple("rotation_degrees",3,1440,1.f);
                frame.values[6]=.01f*integer(k,"scale_percent",q,100,1,2000);
                frame.values[7]=float(integer(k,"clip_tick",q,0,0,216000));
                model.keys.push_back(frame);
            }
            show.models.push_back(std::move(model));
        }
    }
    return show;
}
} // namespace waterengine::runner