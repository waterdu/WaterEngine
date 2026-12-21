#pragma once
#include "waterengine/config/strict_json.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace waterengine::runner::touch_preview {
enum class Action { move,a,b,c,dash,jump,up,down,left,right,confirm,back,restart };
constexpr std::array names{"move","a","b","c","dash","jump","up","down","left","right","confirm","back","restart"};
inline unsigned combat(Action a) noexcept {
    return a>=Action::a && a<=Action::jump ? 1u<<(unsigned(a)-unsigned(Action::a)) : 0;
}
inline unsigned navigation(Action a) noexcept {
    return a>=Action::up && a<=Action::restart ? 1u<<(unsigned(a)-unsigned(Action::up)) : 0;
}
enum class Mode { menu, versus, practice, online, paused, result, count };
enum class Anchor { relative, bottom_left, bottom_right };
struct Pad { Action action{}; int x{},y{},radius{}; Anchor anchor{}; std::string icon; };
struct Floating { int width{},height{}; bool eight_way{}; };
struct Layout {
    int dead=160,gutter=18;
    std::optional<Floating> floating;
    std::array<std::vector<Pad>,unsigned(Mode::count)> by_mode;
};
inline Layout parse(std::string_view text) {
    using namespace waterengine::config;
    const auto bad=[](std::string value){throw std::runtime_error("touch_layout."+value);};
    if(text.empty() || text.size()>64*1024) bad("expected between 1 and 65536 bytes");
    JsonValue doc; std::string at,why;
    if(!parse_strict_json(text,doc,at,why)) bad(at+": "+why);
    if(!doc.is_object()) bad("expected an object");
    const auto field=[&](const JsonObject& d,std::string_view name)->const JsonValue& {
        const auto it=d.find(std::string(name));
        if(it==d.end()) bad(std::string(name)+": required");
        return it->second;
    };
    const auto number=[&](const JsonObject& d,std::string_view name,int lo,int hi) {
        const auto& v=field(d,name); if(!v.is_int() || v.as_int()<lo || v.as_int()>hi) bad(std::string(name)+": outside permitted range");
        return int(v.as_int());
    };
    const auto word=[&](const JsonObject& d,std::string_view name)->const std::string& {
        const auto& v=field(d,name);
        if(!v.is_string() || v.as_string().empty() || v.as_string().size()>40) bad(std::string(name)+": invalid string");
        return v.as_string();
    };
    const auto object=[&](const JsonObject& d,std::string_view name)->const JsonObject& {
        const auto& v=field(d,name); if(!v.is_object()) bad(std::string(name)+": expected an object");
        return v.as_object();
    };
    const auto list=[&](const JsonObject& d,std::string_view name)->const JsonArray& {
        const auto& v=field(d,name); if(!v.is_array() || v.as_array().size()>24) bad(std::string(name)+": expected at most 24 entries");
        return v.as_array();
    };
    const auto& root=doc.as_object();
    number(root,"schema",1,1);
    if(root.contains("orientation") && word(root,"orientation")!="landscape") bad("orientation: preview needs landscape");
    Layout l;
    if(root.contains("dead_zone_permille")) l.dead=number(root,"dead_zone_permille",0,600);
    if(root.contains("gutter_permille")) l.gutter=number(root,"gutter_permille",0,100);
    if(root.contains("floating_move")) {
        const auto& f=object(root,"floating_move");
        const auto& eight=field(f,"eight_way");
        if(!eight.is_bool()) bad("floating_move.eight_way: expected boolean");
        l.floating=Floating{number(f,"width",100,1000),number(f,"height",100,1000),eight.as_bool()};
    }
    const auto& modes=object(root,"modes");const auto& layouts=object(root,"layouts");const auto& groups=object(root,"groups");
    constexpr std::array mode_names={"menu","versus","practice","online","paused","result"};
    for(size_t i=0;i<mode_names.size();++i) {
        auto& out=l.by_mode[i];
        for(const auto& group:list(layouts,word(modes,mode_names[i]))) {
            if(!group.is_string()) bad("layout group: expected an id string");
            for(const auto& node:list(groups,group.as_string())) {
                if(!node.is_object() || out.size()==24) bad("group: max 24 pads");
                const auto& p=node.as_object();
                const auto a=word(p,"action"); const auto it=std::find(names.begin(),names.end(),a);
                if(it==names.end()) bad("action: unsupported "+a);
                const auto act=Action(it-names.begin());
                if(std::any_of(out.begin(),out.end(),[&](auto p){return p.action==act;})) bad("action: duplicate "+a);
                Pad pad{act,number(p,"x",0,1000),number(p,"y",0,1000),number(p,"radius",25,200)};
                if(p.contains("anchor")){
                    const auto& name=word(p,"anchor");
                    if(name=="bottom_left")pad.anchor=Anchor::bottom_left;
                    else if(name=="bottom_right")pad.anchor=Anchor::bottom_right;
                    else bad("anchor: expected bottom_left or bottom_right");
                }
                if(p.contains("icon")){
                    pad.icon=word(p,"icon");
                    bool end=false;
                    for(char c:pad.icon){
                        if(c=='/' && end){end=false;continue;}
                        if((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-'){end=true;continue;}
                        bad("icon: expected a registered image ID, not a path");
                    }
                    if(!end)bad("icon: empty image segment");
                }
                out.push_back(std::move(pad));
            }
        }
    }
    return l;
}
struct Point { float x{},y{}; };
struct Insets { int left{},top{},right{},bottom{}; bool operator==(const Insets&) const = default; };
struct Disc { Action action{}; Point center{}; float radius{}; std::string_view icon; };
struct Box {
    Point min{},max{};
    bool contains(Point p) const noexcept { return p.x>=min.x && p.x<max.x && p.y>=min.y && p.y<max.y; }
};
struct Sample {
    int x{},z{};
    unsigned held{},pressed{},released{},nav{};
    float dx{},dy{},notches{};
};
class Controller {
    struct Pointer { int64_t id{}; int disc=-2; Point last{}; };
    static constexpr int free_touch=-1, empty=-2, consumed_touch=-3;
    std::array<Pointer,8> fingers_{};
    std::vector<Disc> pads_;
    Sample s_{};
    Point stick_{},origin_{};
    Box safe_box_{},move_box_{};
    const Layout& layout_;
    Mode mode_=Mode::count;
    int w_{},h_{};
    Insets safe_{};
    static bool valid(Point p) noexcept { return std::isfinite(p.x) && std::isfinite(p.y); }
    static float distance(Point p,Point q) noexcept {return std::hypot(p.x-q.x,p.y-q.y);}
    static float pinch(float from,float to) noexcept {
        // One wheel notch is a 2^(1/6) separation ratio. Real and simulated pinch share this meter.
        return from>=4.f && to>=4.f ? std::clamp(6.f*std::log2(to/from),-3.f,3.f) : 0.f;
    }
    Pointer* find(int64_t id) noexcept {
        for(auto& f:fingers_) if(f.disc!=empty && f.id==id)return &f;
        return nullptr;
    }
    float separation() const noexcept {
        const Pointer* first=nullptr;
        for(const auto& f:fingers_) if(f.disc==free_touch){
            if(first) return distance(first->last,f.last);
            first=&f;
        }
        return 0.f;
    }
    int nearest(Point p) const noexcept {
        int idx=free_touch; float best=2.f;
        for(size_t i=0;i<pads_.size();++i) {
            if(layout_.floating && pads_[i].action==Action::move)continue;
            const auto d=distance(p,pads_[i].center)/pads_[i].radius;
            if(d<=1.f && d<best){idx=int(i);best=d;}
        }
        if(idx>=0 || !layout_.floating || !move_box_.contains(p))return idx;
        for(size_t i=0;i<pads_.size();++i)if(pads_[i].action==Action::move)return int(i);
        return idx;
    }
    void update_buttons() noexcept {
        unsigned next=0;
        for(const auto& f:fingers_) if(f.disc>=0) next|=combat(pads_[size_t(f.disc)].action);
        s_.pressed|=next&~s_.held;s_.released|=s_.held&~next;s_.held=next;
    }
    void axis(const Disc& d,Point p) noexcept {
        const auto origin=layout_.floating?origin_:d.center;
        const float x=p.x-origin.x,z=p.y-origin.y,mag=std::hypot(x,z),
                    dead=d.radius*layout_.dead*.001f;
        const auto k=mag>dead?std::min(1.f,(mag-dead)/(d.radius-dead))/mag:0.f;
        const auto n=mag>d.radius?d.radius/mag:1.f;
        stick_={x*n,z*n};
        if(layout_.floating && layout_.floating->eight_way && k>0.f){
            constexpr float eighth_turn=.7853981633974483f;
            const auto octant=unsigned(int(std::nearbyint(std::atan2(z,x)/eighth_turn))+8)&7u;
            constexpr int vx[]{127,90,0,-90,-127,-90,0,90},vz[]{0,90,127,90,0,-90,-127,-90};
            s_.x=vx[octant];s_.z=vz[octant];
        }else{s_.x=int(std::lround(x*k*127.f));s_.z=int(std::lround(z*k*127.f));}
    }
public:
    explicit Controller(const Layout& l) : layout_(l) {pads_.reserve(24);}
    void clear() noexcept {fingers_={};s_={};stick_={};origin_={};}
    void place(Mode mode,int w,int h,Insets safe) {
        if(mode==mode_ && w==w_ && h==h_ && safe==safe_) return;
        mode_=mode; w_=w; h_=h; safe_=safe; clear();pads_.clear();safe_box_={};move_box_={};
        if(mode_==Mode::count || w<h || w<2 || h<2)return;
        const float iw=float(std::max(1,w-safe.left-safe.right)),ih=float(std::max(1,h-safe.top-safe.bottom));
        if(iw<16.f || ih<16.f)return;
        const float small=std::min(iw,ih), trim=small*layout_.gutter*.001f;
        const Box safe_box{{float(safe.left),float(safe.top)},{float(w-safe.right),float(h-safe.bottom)}};
        safe_box_=safe_box;
        if(layout_.floating)move_box_={{safe_box.min.x,safe_box.max.y-small*layout_.floating->height*.001f},
                                      {safe_box.min.x+small*layout_.floating->width*.001f,safe_box.max.y}};
        const Box inset{{safe_box.min.x+trim,safe_box.min.y+trim},{safe_box.max.x-trim,safe_box.max.y-trim}};
        for(const auto& p:layout_.by_mode[unsigned(mode)]) {
            const float r=std::max(3.f,small*p.radius*.001f);
            if(inset.max.x-inset.min.x<2*r || inset.max.y-inset.min.y<2*r)continue;
            float x{},y{};
            if(p.anchor==Anchor::relative){
                x=inset.min.x+(iw-2.f*trim)*p.x*.001f;y=inset.min.y+(ih-2.f*trim)*p.y*.001f;
            }else{
                x=p.anchor==Anchor::bottom_left?safe_box.min.x+small*p.x*.001f:safe_box.max.x-small*p.x*.001f;
                y=safe_box.max.y-small*p.y*.001f;
            }
            pads_.push_back({p.action,{std::clamp(x,inset.min.x+r,inset.max.x-r),
                                     std::clamp(y,inset.min.y+r,inset.max.y-r)},r,p.icon});
        }
    }
    bool owns(int64_t id) noexcept {return find(id)!=nullptr;}
    bool stick_owned(int64_t id) noexcept {
        auto* f=find(id);return f && f->disc>=0 && pads_[size_t(f->disc)].action==Action::move;
    }
    bool down(int64_t id, Point p,bool empty_can_look) noexcept {
        if(!valid(p) || find(id))return false;
        int idx=nearest(p);
        if(idx<0 && (!empty_can_look || !safe_box_.contains(p)))return false;
        if(idx>=0 && pads_[size_t(idx)].action==Action::move)
            for(const auto& f:fingers_)if(f.disc==idx){if(!layout_.floating)return false;idx=consumed_touch;break;}
        for(auto& f:fingers_) if(f.disc==empty){
            f={id,idx,p};
            if(idx>=0) {
                const auto& d=pads_[size_t(idx)];
                s_.nav|=navigation(d.action);
                if(d.action==Action::move){origin_=p;axis(d,p);}
            }
            update_buttons();
            return true;
        }
        return false;
    }
    bool move(int64_t id,Point p) noexcept {
        auto* f=find(id);if(!f || !valid(p))return false;
        const auto last=f->last;const float before=f->disc==free_touch?separation():0;
        f->last=p;
        if(f->disc>=0) {
            const auto& d=pads_[size_t(f->disc)];
            if(d.action==Action::move)axis(d,p);
        } else if(before>=4.f) s_.notches+=pinch(before,separation());
        else if(f->disc==free_touch) {
            size_t free=0;for(const auto& one:fingers_) if(one.disc==free_touch)++free;
            if(free==1){s_.dx+=std::clamp(p.x-last.x,-400.f,400.f);s_.dy+=std::clamp(p.y-last.y,-400.f,400.f);}
        }
        return true;
    }
    bool up(int64_t id) noexcept {
        auto* f=find(id);if(!f)return false;
        if(f->disc>=0 && pads_[size_t(f->disc)].action==Action::move) {s_.x=s_.z=0;stick_={};}
        f->disc=empty;update_buttons();return true;
    }
    float wheel(float delta) noexcept {
        if(!std::isfinite(delta))return 0;
        const float n=pinch(64.f,64.f*std::exp2(std::clamp(delta,-3.f,3.f)/6.f));
        s_.notches+=n;return n;
    }
    Sample take() noexcept {
        const auto copy=s_;s_.pressed=s_.released=s_.nav=0;s_.dx=s_.dy=s_.notches=0;
        return copy;
    }
    const auto& pads() const noexcept {return pads_;}
    Point stick() const noexcept {return stick_;}
    Point center(size_t i) const noexcept {
        return layout_.floating && pads_[i].action==Action::move && active(i)?origin_:pads_[i].center;
    }
    bool active(size_t i) const noexcept {
        for(const auto& f:fingers_) if(f.disc==int(i))return true;
        return false;
    }
};
}
