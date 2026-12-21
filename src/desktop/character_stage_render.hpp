#pragma once

#include "waterengine/animation/character_stage.hpp"
#include "waterengine/animation/contact_pose.hpp"
#include "waterengine/lua_host.hpp"

#include <filament/TransformManager.h>
#include <filament/RenderableManager.h>
#include <gltfio/Animator.h>
#include <gltfio/FilamentAsset.h>
#include <gltfio/FilamentInstance.h>
#include <math/mat4.h>
#include <math/quat.h>
#include <bit>
#include <map>
#include <algorithm>
#include <memory>
#include <string_view>
#include <utility>

namespace waterengine::desktop::character_stage {
namespace a=waterengine::animation;
using namespace filament::math;
using Manager=filament::TransformManager;
using Renderables=filament::RenderableManager;
using Cue=waterengine::script::SceneModelCue;
inline constexpr size_t max_active=32, max_new_pools=2, max_source_bytes=12*1024*1024;

inline mat4f local_matrix(const a::LocalPose& p) {
    return mat4f::translation(float3{p.translation.x,p.translation.y,p.translation.z}) *
           mat4f(quatf{p.rotation.w,p.rotation.x,p.rotation.y,p.rotation.z}) *
           mat4f::scaling(float3{p.scale.x,p.scale.y,p.scale.z});
}
inline mat4f affine_matrix(const a::Affine3x4& pose) {
    const auto& a=pose.m;
    return mat4f(float4{a[0][0],a[1][0],a[2][0],0},float4{a[0][1],a[1][1],a[2][1],0},
                 float4{a[0][2],a[1][2],a[2][2],0},float4{a[0][3],a[1][3],a[2][3],1});
}
inline bool invertible(const a::Affine3x4& pose) {
    const auto& a=pose.m;
    const double det=double(a[0][0])*(double(a[1][1])*a[2][2]-double(a[1][2])*a[2][1])-
        double(a[0][1])*(double(a[1][0])*a[2][2]-double(a[1][2])*a[2][0])+
        double(a[0][2])*(double(a[1][0])*a[2][1]-double(a[1][1])*a[2][0]);
    return std::isfinite(det) && std::abs(det)>1e-8;
}
struct Pool {
    explicit Pool(a::AnimPlayer v): clips(std::move(v)){}
    a::AnimPlayer clips;
    std::optional<a::contacts::Plan> contact_plan;
    std::vector<std::string> names;
    std::vector<mat4f> rest;
    std::vector<bool> bound;
    std::vector<a::GlbSkin> skins;
    std::vector<std::pair<size_t,size_t>> skinned_nodes; // (node, skin)
    std::map<std::string,size_t,std::less<>> by_name, by_clip;
    std::vector<a::LocalPose> pose;
    std::vector<a::Affine3x4> model;
    std::vector<float> weights;
};
inline std::unique_ptr<Pool> from_glb(std::span<const uint8_t> bytes) {
    if(bytes.empty()||bytes.size()>max_source_bytes)return {};
    auto glb=a::parse_glb(std::as_bytes(bytes));
    if(!glb || glb->skins.empty() || glb->bones.size()>a::stage::maximum_nodes ||
       glb->animations.empty() || glb->animations.size()>a::stage::maximum_clips ||
       glb->node_names.size()!=glb->bones.size())return {};
    if(std::any_of(glb->animations.begin(),glb->animations.end(),
                  [](auto& clip){return !clip.morph_tracks.empty();}))return {};
    auto player=a::AnimPlayer::from_glb(*glb);
    if(!player)return {};
    auto p=std::make_unique<Pool>(std::move(*player));
    const size_t n=glb->bones.size();
    p->contact_plan=a::contacts::Plan::create(glb->bones);
    p->names=std::move(glb->node_names);
    p->skins=std::move(glb->skins);
    p->rest.reserve(n); p->bound.assign(n,false);
    p->pose.resize(n); p->model.resize(n); p->weights.resize(n);
    for(const auto& s:p->skins){
        if(s.joint_map.empty() || s.joint_map.size()>255 || s.inverse_bind.size()!=s.joint_map.size())return {};
        for(int j:s.joint_map)p->bound.at(size_t(j))=true;
    }
    for(size_t i=0;i<n;++i)if(glb->node_skins[i]>=0){
        p->skinned_nodes.emplace_back(i,size_t(glb->node_skins[i])); p->bound[i]=true;
    }
    if(p->skinned_nodes.empty() || p->skinned_nodes.size()>16)return {};
    for(size_t k=0;k<glb->animations.size();++k){
        const auto& clip=glb->animations[k];
        if(!p->by_clip.emplace(clip.name,k).second)return {};
        for(size_t i=0;i<n;++i){
            const auto& t=clip.tracks[i];
            if(!t.translation.keys.empty() || !t.rotation.keys.empty() || !t.scale.keys.empty())
                p->bound[i]=true;
        }
    }
    for(size_t i=0;i<n;++i){
        if(p->bound[i] && (p->names[i].empty() || !p->by_name.emplace(p->names[i],i).second))return {};
        p->rest.push_back(local_matrix(glb->bones[i].bind_pose));
    }
    return p;
}
struct Instance {
    std::vector<Manager::Instance> joints;
    std::vector<a::Affine3x4> model_poses;
    std::vector<mat4f> joint_locals;
    std::vector<Renderables::Instance> meshes;
    std::vector<std::vector<mat4f>> palettes;
    bool touched=false, last_loop=true;
    uint32_t quantized_tick=0;
    std::string last_clip;
    std::optional<waterengine::script::StagePoseCue> last;
    a::contacts::Report contacts;
};
inline std::unique_ptr<Instance> bind(Pool& p,const filament::gltfio::FilamentInstance& actor,Manager& tm,Renderables& rm) {
    if(actor.getSkinCount()!=p.skins.size() || !actor.getAsset())return {};
    auto result=std::make_unique<Instance>();
    result->joints.resize(p.names.size());
    result->model_poses.resize(p.names.size());
    result->joint_locals.resize(p.names.size());
    result->meshes.resize(p.skinned_nodes.size());
    result->palettes.resize(p.skinned_nodes.size());
    for(size_t m=0;m<p.skinned_nodes.size();++m)
        result->palettes[m].resize(p.skins[p.skinned_nodes[m].second].joint_map.size());
    auto asset=actor.getAsset();
    for(size_t i=0;i<actor.getEntityCount();++i){
        auto ent=actor.getEntities()[i];
        const char* name=asset->getName(ent);
        if(!name)continue;
        const auto found=p.by_name.find(name);
        if(found==p.by_name.end())continue;
        auto& dst=result->joints[found->second];
        if(dst || !tm.getInstance(ent))return {};
        dst=tm.getInstance(ent);
        for(size_t m=0;m<p.skinned_nodes.size();++m)if(p.skinned_nodes[m].first==found->second)
            result->meshes[m]=rm.getInstance(ent);
    }
    for(size_t k=0;k<p.skins.size();++k){
        const auto joints=actor.getJointsAt(k);
        const auto& map=p.skins[k].joint_map;
        if(!joints || actor.getJointCountAt(k)!=map.size())return {};
        for(size_t j=0;j<map.size();++j)
            if(result->joints[size_t(map[j])]!=tm.getInstance(joints[j]))return {};
    }
    for(size_t i=0;i<p.bound.size();++i)if(p.bound[i]&&!result->joints[i])return {};
    if(std::any_of(result->meshes.begin(),result->meshes.end(),[](auto m){return !m;}))return {};
    return result;
}
enum class Result { applied, held, bad_clip, bad_mask, bad_pose, unsupported, budget };
inline const char* message(Result r) {
    switch(r){
        case Result::applied:return "applied";
        case Result::held:return "held";
        case Result::bad_clip:return "clip_missing";
        case Result::bad_mask:return "bone_missing";
        case Result::bad_pose:return "pose_rejected";
        case Result::unsupported:return "unsupported_asset_binding";
        case Result::budget:return "instance_budget";
    }
    return "unknown";
}
inline void submit(const Instance& i,Manager& tm,Renderables& rm){
    // Write the mesh-local palette calculated from the same immutable model
    // pose as attachments, avoiding dependencies on the Filament transform cache.
    for(size_t m=0;m<i.meshes.size();++m)
        rm.setBones(i.meshes[m],i.palettes[m].data(),i.palettes[m].size());
    tm.openLocalTransformTransaction();
    for(size_t j=0;j<i.joints.size();++j)if(i.joints[j])tm.setTransform(i.joints[j],i.joint_locals[j]);
    tm.commitLocalTransformTransaction();
}
// Only used in authored diagnostics, never read by game logic.
inline uint64_t pose_receipt(const Instance& i){
    uint64_t hash=1469598103934665603ull;
    for(const auto& b:i.model_poses)for(const auto& row:b.m)
        for(float f:row){hash^=std::bit_cast<uint32_t>(f);hash*=1099511628211ull;}
    return hash;
}
inline const char* contact_name(a::contacts::Result code) {
    switch(code) {
        case a::contacts::Result::applied:return "applied";
        case a::contacts::Result::clamped:return "clamped";
        case a::contacts::Result::unsupported:return "unsupported";
        default:return "unchanged";
    }
}
inline a::contacts::Report solve_contacts(Pool& p,const waterengine::script::StagePoseContacts& c) {
    using a::contacts::Result;
    constexpr a::contacts::Report invalid{Result::unsupported};
    if(!p.contact_plan||c.limbs.size()>a::contacts::max_contact_chains)return invalid;
    const auto vector=[](const auto& v){return a::Vec3{v.x,v.y,v.z};};
    const auto bone=[&](const std::string& s) {
        const auto it=p.by_name.find(s);return it==p.by_name.end()?-1:int(it->second);
    };
    const auto target=[&](const auto& v)->std::optional<a::Vec3>{
        if(v.bone.empty())return vector(v.point);
        const int anchor=bone(v.bone);
        if(anchor<0)return {};
        return p.model[size_t(anchor)].transform_point(vector(v.point));
    };
    std::array<a::contacts::Contact,a::contacts::max_contact_chains> e{};
    for(size_t j=0;j<c.limbs.size();++j){
        const auto& limb=c.limbs[j];
        const auto t=target(limb.target);
        if(!t)return invalid;
        auto& d=e[j];
        d.upper=bone(limb.upper);d.lower=bone(limb.lower);d.end=bone(limb.tip);
        d.target=*t;d.pole=vector(limb.pole);d.weight=.01f*float(limb.weight_percent);
        if(limb.tip_axis&&limb.goal_axis){
            d.align=true;d.end_axis=vector(*limb.tip_axis);d.goal_axis=vector(*limb.goal_axis);
        }
    }
    std::optional<a::contacts::Aim> aim;
    if(c.aim){
        const auto t=target(c.aim->target);
        if(!t)return invalid;
        aim=a::contacts::Aim{bone(c.aim->bone),*t,vector(c.aim->forward),
                             .01f*float(c.aim->weight_percent),float(c.aim->max_degrees)};
    }
    return p.contact_plan->solve(p.pose,p.model,std::span(e.data(),c.limbs.size()),aim);
}
inline Result apply(Pool& p,Instance& i,Manager& tm,Renderables& rm,
                    const Cue& q,uint32_t stride) {
    const auto& s=*q.stage_pose;
    const auto stepped=q.tick-q.tick%stride;
    if(i.touched && i.quantized_tick==stepped && i.last_clip==q.clip && i.last_loop==q.loop && i.last==s){
        submit(i,tm,rm);
        return Result::held;
    }
    const auto base=p.by_clip.find(q.clip);
    const auto layer=s.layer_clip.empty()?p.by_clip.end():p.by_clip.find(s.layer_clip);
    if(base==p.by_clip.end() || (!s.layer_clip.empty() && layer==p.by_clip.end()))return Result::bad_clip;
    std::span<const float> weights;
    if(!s.weights.empty()){
        std::fill(p.weights.begin(),p.weights.end(),0.0f); // sparse selections mask all unlisted nodes
        for(const auto& w:s.weights){
            const auto it=p.by_name.find(w.bone);
            if(it==p.by_name.end())return Result::bad_mask;
            p.weights[it->second]=0.01f*float(w.percent);
        }
        weights=p.weights;
    }
    const auto query=a::stage::gait_query(p.clips,base->second,
         layer==p.by_clip.end()?std::optional<size_t>{}:std::optional<size_t>{layer->second},
         {q.tick,s.phase_ticks,s.speed_percent,s.blend_percent,stride,q.loop,s.phase_lock},weights);
    if(!query || !p.clips.evaluate(*query,p.pose,p.model))return Result::bad_pose;
    i.contacts=s.contacts?solve_contacts(p,*s.contacts):a::contacts::Report{};
    for(const auto& [node, _]:p.skinned_nodes)if(!invertible(p.model[node]))return Result::bad_pose;
    for(size_t m=0;m<p.skinned_nodes.size();++m){
        const auto [node, skin_id]=p.skinned_nodes[m];
        const auto& skin=p.skins[skin_id];
        const auto from_model=inverse(affine_matrix(p.model[node]));
        for(size_t j=0;j<skin.joint_map.size();++j)
            i.palettes[m][j]=from_model*affine_matrix(p.model[size_t(skin.joint_map[j])])*
                affine_matrix(skin.inverse_bind[j]);
    }
    for(size_t j=0;j<i.joints.size();++j)if(i.joints[j])i.joint_locals[j]=local_matrix(p.pose[j]);
    submit(i,tm,rm);
    std::copy(p.model.begin(),p.model.end(),i.model_poses.begin());
    i.quantized_tick=stepped;i.touched=true;i.last_loop=q.loop;i.last=s;i.last_clip=q.clip;
    return Result::applied;
}
inline void restore(const Pool& p,Instance& i,Manager& tm,filament::gltfio::Animator& animator) {
    if(!i.touched)return;
    tm.openLocalTransformTransaction();
    for(size_t j=0;j<i.joints.size();++j)if(i.joints[j])tm.setTransform(i.joints[j],p.rest[j]);
    tm.commitLocalTransformTransaction();
    animator.updateBoneMatrices();
    i.touched=false;i.last.reset();
}
// The Filament world-cache may be local or pending until beginFrame. Use
// the same CPU model-space sample as the skin and the authored root matrix.
inline std::optional<mat4f> socket(const Pool& p,const Instance& i,const mat4f& world,std::string_view name){
    const auto it=p.by_name.find(name);
    if(it==p.by_name.end() || !i.touched || !i.joints[it->second])return {};
    return world*affine_matrix(i.model_poses[it->second]);
}
} // namespace waterengine::desktop::character_stage
