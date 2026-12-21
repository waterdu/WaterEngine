#include "waterengine/animation/contact_pose.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace waterengine::animation::contacts {
namespace {
constexpr float tolerance = 1.0e-5f;
constexpr float pi = 3.14159265358979323846f;
Vec3 add(Vec3 a, Vec3 b) noexcept {return {a.x+b.x,a.y+b.y,a.z+b.z};}
Vec3 sub(Vec3 a, Vec3 b) noexcept {return {a.x-b.x,a.y-b.y,a.z-b.z};}
Vec3 mul(Vec3 a,float s) noexcept {return {a.x*s,a.y*s,a.z*s};}
float dot(Vec3 a,Vec3 b) noexcept {return a.x*b.x+a.y*b.y+a.z*b.z;}
Vec3 cross(Vec3 a,Vec3 b) noexcept {return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
float length(Vec3 v) noexcept {return std::sqrt(dot(v,v));}
bool finite(Vec3 v) noexcept {return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);}
bool finite_matrix(const Affine3x4 &m) noexcept {
    for(const auto& r:m.m)for(float x:r)if(!std::isfinite(x))return false;
    return true;
}
bool weight_valid(float w) noexcept {return std::isfinite(w)&&w>=0&&w<=1;}
std::optional<Vec3> unit(Vec3 v) noexcept {
    const auto l=length(v);
    if(!std::isfinite(l)||l<=tolerance)return {};
    return mul(v,1.0f/l);
}
Vec3 perp(Vec3 v, Vec3 unit_axis) noexcept {return sub(v,mul(unit_axis,dot(unit_axis,v)));}
Vec3 least_axis(Vec3 v) noexcept {
    if(std::abs(v.x)<=std::abs(v.y)&&std::abs(v.x)<=std::abs(v.z))return {1,0,0};
    return std::abs(v.y)<=std::abs(v.z)?Vec3{0,1,0}:Vec3{0,0,1};
}
Vec3 pos(const Affine3x4 &m) noexcept {return {m.m[0][3],m.m[1][3],m.m[2][3]};}
Vec3 column(const Affine3x4 &m,int i) noexcept {return {m.m[0][i],m.m[1][i],m.m[2][i]};}
Vec3 direction(const Affine3x4 &m,Vec3 v) noexcept {
    return add(add(mul(column(m,0),v.x),mul(column(m,1),v.y)),mul(column(m,2),v.z));
}
std::optional<std::array<Vec3,3>> rotation_basis(const Affine3x4 &m) noexcept {
    const auto a=column(m,0),b=column(m,1),c=column(m,2);
    const auto x=length(a),y=length(b),z=length(c);
    if(!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(z)||
       x<tolerance||y<tolerance||z<tolerance||
       std::abs(x-y)>0.001f*x||std::abs(x-z)>0.001f*x)return {};
    const auto u=mul(a,1.0f/x),v=mul(b,1.0f/y),w=mul(c,1.0f/z);
    if(std::abs(dot(u,v))>0.001f||std::abs(dot(u,w))>0.001f||std::abs(dot(v,w))>0.001f||
       dot(cross(u,v),w)<0.999f)return {};
    return std::array<Vec3,3>{u,v,w};
}
bool valid_local(const LocalPose& p) noexcept {
    const auto q=p.rotation;
    const float n=q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w;
    return finite(p.scale)&&finite(p.translation)&&std::isfinite(n)&&n>1.0e-12f;
}
Affine3x4 to_affine(const LocalPose& p) noexcept {
    const auto [x,y,z,w]=p.rotation;
    const auto [sx,sy,sz]=p.scale;
    const auto [tx,ty,tz]=p.translation;
    const float k=2.0f/(x*x+y*y+z*z+w*w);
    return {{{(1-k*(y*y+z*z))*sx,k*(x*y-z*w)*sy,k*(x*z+y*w)*sz,tx},
             {k*(x*y+z*w)*sx,(1-k*(x*x+z*z))*sy,k*(y*z-x*w)*sz,ty},
             {k*(x*z-y*w)*sx,k*(y*z+x*w)*sy,(1-k*(x*x+y*y))*sz,tz}}};
}
Affine3x4 compose(const Affine3x4& a,const Affine3x4& b) noexcept {
    Affine3x4 m;
    for(int i=0;i<3;++i) {
        for(int j=0;j<4;++j) m.m[i][j]=a.m[i][0]*b.m[0][j]+a.m[i][1]*b.m[1][j]+a.m[i][2]*b.m[2][j];
        m.m[i][3]+=a.m[i][3];
    }
    return m;
}
Quaternion multiply(Quaternion q, Quaternion r) noexcept {
    const auto a=Vec3{q.x,q.y,q.z},b=Vec3{r.x,r.y,r.z};
    const auto v=add(add(mul(b,q.w),mul(a,r.w)),cross(a,b));
    return {v.x,v.y,v.z,q.w*r.w-dot(a,b)};
}
bool rotate(LocalPose& local,const Affine3x4& parent,Vec3 from,Vec3 to,float weight,float cap) noexcept {
    auto base=rotation_basis(parent);
    const auto f=unit(from),t=unit(to);
    if(!base||!f||!t)return false;
    const auto prod=std::clamp(dot(*f,*t),-1.0f,1.0f);
    auto turn_axis=unit(cross(*f,*t));
    if(!turn_axis&&prod>0)return true;
    if(!turn_axis)turn_axis=unit(cross(*f,least_axis(*f)));
    if(!turn_axis)return false;
    const auto axis=Vec3{dot(*turn_axis,(*base)[0]),dot(*turn_axis,(*base)[1]),dot(*turn_axis,(*base)[2])};
    const float theta=std::min(std::acos(prod),cap)*weight*0.5f,k=std::sin(theta);
    const Quaternion q{axis.x*k,axis.y*k,axis.z*k,std::cos(theta)};
    auto o=multiply(q,local.rotation);
    const float n=std::sqrt(o.x*o.x+o.y*o.y+o.z*o.z+o.w*o.w);
    if(!std::isfinite(n)||n<=tolerance)return false;
    local.rotation={o.x/n,o.y/n,o.z/n,o.w/n};
    return true;
}
} // anonymous

std::optional<Plan> Plan::create(std::span<const Bone> bones) {
    if(bones.empty()||bones.size()>max_contact_nodes)return {};
    const auto s=Skeleton::create(bones);
    if(!s)return {};
    Plan p{};
    p.count_=bones.size();
    for(std::size_t i=0;i<p.count_;++i)p.parents_[i]=bones[i].parent;
    std::copy(s->traversal_order().begin(),s->traversal_order().end(),p.order_.begin());
    return p;
}

Report Plan::solve(std::span<LocalPose> local,std::span<Affine3x4> model,
                   std::span<const Contact> chains,std::optional<Aim> aim) const noexcept {
    if(chains.empty()&&!aim)return {};
    constexpr Report invalid{Result::unsupported};
    if(chains.size()>max_contact_chains||local.size()<count_||model.size()<count_)return invalid;
    const auto n=count_;
    auto valid_id=[n](int i){return (i>=0&&std::size_t(i)<n);};
    std::array<int,max_contact_chains+1> roots{};
    std::size_t roots_size=0;
    auto add_root=[&](int root){
        auto contains=[&](int a,int b){for(;b>=0;b=parents_[b])if(a==b)return true;return false;};
        for(std::size_t i=0;i<roots_size;++i)
            if(contains(root,roots[i])||contains(roots[i],root))return false;
        roots[roots_size++]=root;
        return true;
    };
    unsigned active=0;
    for(const auto& c:chains){
        if(!weight_valid(c.weight)||!valid_id(c.upper)||!valid_id(c.lower)||!valid_id(c.end)||
           parents_[c.lower]!=c.upper||parents_[c.end]!=c.lower||!finite(c.target)||!unit(c.pole)||
           (c.align&&(!unit(c.end_axis)||!unit(c.goal_axis))))return invalid;
        if(c.weight==0)continue;
        if(!add_root(c.upper))return invalid;
        ++active;
    }
    if(aim){
        if(!valid_id(aim->head)||!weight_valid(aim->weight)||!std::isfinite(aim->max_degrees)||
           aim->max_degrees<0||aim->max_degrees>180||!finite(aim->target)||!unit(aim->forward))return invalid;
        if(aim->weight==0||aim->max_degrees==0)aim.reset();
        else if(!add_root(aim->head))return invalid;
    }
    if(!active&&!aim)return {};
    std::array<LocalPose,max_contact_nodes> work;
    std::array<Affine3x4,max_contact_nodes> matrices;
    for(std::size_t j=0;j<n;++j){
        if(!valid_local(local[j])||!finite_matrix(model[j]))return invalid;
        work[j]=local[j];matrices[j]=model[j];
    }
    const Affine3x4 identity{};
    auto parent_of=[&](int j)->const Affine3x4&{const int p=parents_[j];return p>=0?matrices[p]:identity;};
    auto update=[&](int j){ matrices[j]=compose(parent_of(j),to_affine(work[j]));return finite_matrix(matrices[j]); };
    bool clamped=false;
    float worst=0;
    for(const auto& c:chains){
        if(c.weight==0)continue;
        const auto u=c.upper, l=c.lower, e=c.end;
        if(!rotation_basis(matrices[u])||!rotation_basis(matrices[l])||!rotation_basis(matrices[e])||
           !rotation_basis(parent_of(u)))return invalid;
        const auto a=pos(matrices[u]),b=pos(matrices[l]),old_end=pos(matrices[e]);
        const auto L=length(sub(b,a)),R=length(sub(old_end,b));
        if(!std::isfinite(L)||!std::isfinite(R)||std::min(L,R)<4*tolerance)return invalid;
        const auto target=add(old_end,mul(sub(c.target,old_end),c.weight)), ray=sub(target,a);
        auto aim_dir=unit(ray);
        if(!aim_dir)aim_dir=unit(sub(old_end,a));
        if(!aim_dir)aim_dir=unit(sub(b,a));
        if(!aim_dir)return invalid;
        auto bend=unit(perp(*unit(c.pole),*aim_dir));
        if(!bend)bend=unit(perp(sub(b,a),*aim_dir));
        if(!bend)bend=unit(perp(least_axis(*aim_dir),*aim_dir));
        if(!bend)return invalid;
        // At release, an almost-zero weight must also preserve authored twist.
        // Interpolate the bend direction around the ray in the plane, not a
        // full flip of the elbow/knee when the target contribution is tiny.
        if(c.weight<1)if(const auto in_bend=unit(perp(sub(b,a),*aim_dir))){
            const auto d=std::clamp(dot(*in_bend,*bend),-1.0f,1.0f);
            const auto around=cross(*in_bend,*bend);
            const auto handed=dot(around,*aim_dir)<0?-1.0f:1.0f;
            const auto theta=std::acos(d)*handed*c.weight;
            bend=unit(add(mul(*in_bend,std::cos(theta)),mul(cross(*aim_dir,*in_bend),std::sin(theta))));
        }
        if(!bend)return invalid;
        const auto want=length(ray);
        if(!std::isfinite(want))return invalid;
        const auto d=std::clamp(want,std::abs(L-R)+tolerance,L+R-tolerance);
        if(std::abs(d-want)>tolerance)clamped=true;
        const auto advance=(L*L-R*R+d*d)/(2*d);
        const auto height=std::sqrt(std::max(0.0f,L*L-advance*advance));
        const auto b_goal=add(a,add(mul(*aim_dir,advance),mul(*bend,height)));
        const auto e_goal=add(a,mul(*aim_dir,d));
        if(!rotate(work[u],parent_of(u),sub(b,a),sub(b_goal,a),1,pi)||!update(u)||!update(l)||!update(e))return invalid;
        const auto b_after=pos(matrices[l]);
        if(!rotate(work[l],parent_of(l),sub(pos(matrices[e]),b_after),sub(e_goal,b_after),1,pi)||
           !update(l)||!update(e))return invalid;
        if(c.align&&(!rotate(work[e],parent_of(e),direction(matrices[e],c.end_axis),c.goal_axis,c.weight,pi)||!update(e)))return invalid;
        worst=std::max(worst,length(sub(pos(matrices[e]),target)));
    }
    if(aim){
        const auto j=aim->head;
        if(!rotation_basis(matrices[j])||
           !rotate(work[j],parent_of(j),direction(matrices[j],aim->forward),sub(aim->target,pos(matrices[j])),
                   aim->weight,aim->max_degrees*pi/180.0f))return invalid;
    }
    if(!std::isfinite(worst))return invalid;
    // Once for all descendants: downstream sockets and skinned meshes share
    // precisely the same FK, including children outside the modified chains.
    for(std::size_t j=0;j<n;++j)if(!update(order_[j]))return invalid;
    for(std::size_t j=0;j<n;++j){local[j]=work[j];model[j]=matrices[j];}
    return {clamped?Result::clamped:Result::applied,active,worst,aim.has_value()};
}
}
