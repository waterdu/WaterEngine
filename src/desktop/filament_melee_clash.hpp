#pragma once
#include "waterengine/runner/match_module.h"
#include "waterengine/vfx/vfx_runtime.hpp"
#include <filament/Engine.h>
#include <filament/LightManager.h>
#include <filament/Scene.h>
#include <utils/EntityManager.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace desktop {
// Two small, render-only bursts. Age and seeded appearance are deterministic
// presentation; this code only receives already confirmed contacts.
class FilamentMeleeClash {
    using Vec3=waterengine::vfx::Vec3;
    struct Burst {
        uint64_t step{};
        Vec3 position{};
        std::array<uint32_t,2> rgb{};
        uint8_t grade{},fans{},seed{};
        bool peak{},reduced{};
    };
public:
    static constexpr size_t max_billboards=22;
    FilamentMeleeClash(filament::Engine& engine,filament::Scene& scene) : engine_(engine),scene_(scene) {}
    FilamentMeleeClash(const FilamentMeleeClash&)=delete;
    FilamentMeleeClash& operator=(const FilamentMeleeClash&)=delete;
    ~FilamentMeleeClash() {
        clear();
        if(light_) {
            engine_.destroy(*light_);
            utils::EntityManager::get().destroy(*light_);
        }
    }
    void initialize_light() {
        if(light_) return;
        auto id=utils::EntityManager::get().create();
        using filament::LightManager;
        if(LightManager::Builder(LightManager::Type::POINT).position({0,0,0})
            .falloff(1.35f).intensity(0.f).color({1.f,.76f,.47f}).castShadows(false).build(engine_,id)==LightManager::Builder::Success)
            light_=id;
        else utils::EntityManager::get().destroy(id);
    }
    void clear() noexcept { active_={}; peak_at_.reset(); hide_light(); }
    bool take(const we_present_event_v2& event,uint64_t now,std::array<uint32_t,2> tints,bool reduced) {
        if(!(event.flags & WE_PRESENT_EVENT_HAS_POSITION)) return false;
        auto slot=std::find_if(active_.begin(),active_.end(),[&](const auto& x){return !x || now-x->step>=life;});
        if(slot==active_.end()) slot=std::min_element(active_.begin(),active_.end(),[](const auto& a,const auto& b){return a->step<b->step;});
        const bool peak=!reduced && (!peak_at_ || now-*peak_at_>=20); // avoid repeated hard pulses
        if(peak) peak_at_=now;
        *slot=Burst{now,{event.x/6000.f,event.y/6000.f,event.z/6000.f},tints,uint8_t(event.reserved&255u),
                    uint8_t((event.reserved>>16)&63u),uint8_t(event.id_lo&255u),peak,reduced};
        return true;
    }
    template<size_t N>
    void append(std::array<waterengine::vfx::VfxDrawItem,N>& items,size_t& count,uint64_t now,bool stage_lit) {
        namespace vf=waterengine::vfx;
        const auto draw=[&](Vec3 pos,float w,float h,float roll,vf::Color4 c,float emission) {
            if(count>=N || c.a<=.005f)return;
            auto& item=items[count++];
            item.primitive=vf::PrimitiveKind::Billboard;
            item.shape=vf::MeshShape::Quad;
            item.blend=vf::BlendMode::Additive;
            item.falloff=vf::FalloffMode::Radial;
            item.position=pos;item.scale={w,h,1.f};item.euler_rad.z=roll;
            item.color=c;item.emissive={c.r*emission,c.g*emission,c.b*emission};
        };
        const Burst* lit=nullptr;
        for(const auto& opt:active_) {
            if(!opt || now<opt->step || now-opt->step>=life) continue;
            const auto& f=*opt; const float age=float(now-f.step);
            const float strength=f.grade==3?1.23f:f.grade==2?1.10f:1.f;
            const float fade=1.f-age/float(life);
            if(age<4.f) {
                const float cool=(1.f-age*.25f);
                if(f.peak) {
                    draw(f.position,.51f*strength*cool,.32f*strength*cool,.30f,{1.f,.85f,.59f,.86f*cool},1.15f);
                    if(age<2.f) draw(f.position,.71f*strength,.051f,-.43f,{1.f,.92f,.75f,.71f*cool},.86f);
                } else draw(f.position,.18f,.10f,.30f,{1.f,.80f,.57f,.42f*cool},.23f);
            }
            if(stage_lit && f.grade>=3 && f.peak && age<3.f && (!lit || lit->step<f.step))lit=&f;
            const float secs=age/60.f;
            for(unsigned seat=0;seat<2;++seat) {
                const float angle=float((f.fans>>(3u*seat))&7u)*.7853981634f;
                const auto c=f.rgb[seat] ? f.rgb[seat] : 0xffcf90u;
                const float r=float((c>>16)&255u)/255.f,g=float((c>>8)&255u)/255.f,b=float(c&255u)/255.f;
                const unsigned num=f.reduced?2u:4u;
                for(unsigned i=0;i<num;++i) {
                    const float drift=float((int(f.seed)+int(i)*73+int(seat)*31)%13-6)*.047f;
                    const float yaw=angle+(i&1u ? 3.14159265f : 0.f)+drift+float(seat)*.095f;
                    const float speed=(f.reduced?1.48f+.42f*float(i):2.45f+.73f*float(i))*strength;
                    const float dx=std::sin(yaw), dz=std::cos(yaw);
                    const float travel=.035f+secs*speed;
                    const float up=secs*(1.07f+.28f*float(i))-3.9f*secs*secs;
                    const Vec3 point{f.position.x+dx*travel,f.position.y+up,f.position.z+dz*travel};
                    draw(point,(.135f+.024f*float(i))*fade,.013f+.004f*fade, yaw*.46f+.35f,
                         {.62f+.38f*r,.34f+.66f*g,.18f+.82f*b,.79f*fade*fade},f.reduced?.26f:.57f);
                }
            }
        }
        if(lit && light_) {
            auto& lm=engine_.getLightManager();
            const auto inst=lm.getInstance(*light_);
            if(inst) {
                lm.setPosition(inst,{lit->position.x,lit->position.y,lit->position.z});
                const float left=1.f-float(now-lit->step)/3.f;
                lm.setIntensity(inst,380.f*left*left);
                if(!light_on_) { scene_.addEntity(*light_);light_on_=true; }
            }
        } else hide_light();
    }
private:
    void hide_light() noexcept {
        if(light_on_ && light_) scene_.remove(*light_);
        light_on_=false;
    }
    static constexpr uint64_t life=15;
    filament::Engine& engine_;
    filament::Scene& scene_;
    std::array<std::optional<Burst>,2> active_{};
    std::optional<uint64_t> peak_at_;
    std::optional<utils::Entity> light_;
    bool light_on_{};
};
} // namespace desktop
