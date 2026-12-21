#include "waterengine/animation/contact_pose.hpp"

#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>

using namespace waterengine::animation;
using namespace waterengine::animation::contacts;

#define CK(x) do {if(!(x)){std::cerr<<__LINE__<<" " #x "\n";std::exit(1);}}while(false)
bool near(float a,float b,float tolerance=.001f){return std::abs(a-b)<tolerance;}
Vec3 sub(Vec3 a,Vec3 b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
float mag(Vec3 a){return std::sqrt(a.x*a.x+a.y*a.y+a.z*a.z);}
Vec3 at(const Affine3x4& v){return v.transform_point({});}
constexpr int N=18;
struct State {
    std::array<LocalPose,N> local;
    std::array<Affine3x4,N> model;
};
State sample(const std::array<Bone,N>& bones) {
    State s{};
    const auto sk=Skeleton::create(bones);
    CK(sk&&sk->sample(0,s.local,s.model));return s;
}
Bone joint(int parent,float x,float y,float z) {
    return {parent,{{x,y,z}}};
}
std::array<Bone,N> bones() {
    return {joint(-1,.08f,1.1f,0),joint(0,-.17f,-.08f,0),joint(1,0,-.47f,.08f),joint(2,0,-.43f,-.08f),
            joint(0,.17f,-.08f,0),joint(4,0,-.47f,.08f),joint(5,0,-.43f,-.08f),
            joint(0,-.24f,.55f,0),joint(7,-.34f,0,.07f),joint(8,-.3f,0,-.07f),
            joint(0,.24f,.55f,0),joint(10,.34f,0,.07f),joint(11,.3f,0,-.07f),
            joint(0,0,.66f,.02f),joint(13,0,.09f,0),joint(9,0,0,-.08f),
            joint(0,0,.2f,-.55f),joint(3,0,-.12f,0)};
}
const std::array<Contact,4> anchors{
    Contact{1,2,3,{-0.11f,.12f,.13f},{0,0,1},1,true,{0,1,0},{0,1,0}},
    Contact{4,5,6,{ .24f,.12f,-.15f},{0,0,1},1,true,{0,1,0},{0,1,0}},
    Contact{7,8,9,{-0.20f,1.55f,-.47f},{-1,0,0},1,true,{0,1,0},{0,1,0}},
    Contact{10,11,12,{.33f,1.45f,-.48f},{1,0,0},1}
};
bool same(const State& a,const State& b){return std::memcmp(&a,&b,sizeof(State))==0;}
void verify() {
    auto B=bones();
    const auto plan=Plan::create(B);
    CK(plan);
    const Aim aim{13,{.75f,1.74f,-1.3f},{0,0,-1},1,75};
    const auto original=sample(B);
    auto A=original;
    auto r=plan->solve(A.local,A.model,{});
    CK(r.result==Result::unchanged&&same(A,original));
    r=plan->solve(A.local,A.model,anchors,aim);
    CK(r.result==Result::applied&&r.chains==4&&r.aimed&&r.max_target_error_m<.002f);
    for(const auto& k:anchors) {
        CK(mag(sub(at(A.model[k.end]),k.target))<.002f);
        CK(near(mag(sub(at(A.model[k.lower]),at(A.model[k.upper]))),mag(sub(at(original.model[k.lower]),at(original.model[k.upper])))));
        CK(near(mag(sub(at(A.model[k.end]),at(A.model[k.lower]))),mag(sub(at(original.model[k.end]),at(original.model[k.lower])))));
    }
    CK(near(at(A.model[17]).y,0)); // sole socket exactly on floor
    auto face=sub(A.model[13].transform_point({0,0,-1}),at(A.model[13]));
    auto target=sub(aim.target,at(A.model[13]));
    CK(mag(sub(face,{target.x/mag(target),target.y/mag(target),target.z/mag(target)}))<.002f);
    auto socket_offset=sub(at(A.model[15]),at(A.model[9]));
    CK(near(mag(socket_offset),.08f)); // descendant recomposes from corrected hand
    CK(mag(sub(at(A.model[15]),at(original.model[15])))>.10f);
    CK(mag(sub(at(A.model[16]),at(original.model[16])))==0); // unsolved sibling
    for(std::size_t i=0;i<B.size();++i){
        CK(mag(sub(A.local[i].translation,original.local[i].translation))==0);
        CK(mag(sub(A.local[i].scale,original.local[i].scale))==0);
    }
    State repeat=sample(B);repeat=sample(B); // no previous frame state from A
    CK(plan->solve(repeat.local,repeat.model,anchors,aim).result==Result::applied&&same(repeat,A));
    auto snap=original;
    auto zero=anchors;
    for(auto& spec:zero)spec.weight=0;
    CK(plan->solve(snap.local,snap.model,zero,Aim{13,{1,2,3},{0,0,-1},0,75}).result==Result::unchanged&&same(snap,original));
    auto small=anchors[0];small.weight=.0001f;
    CK(plan->solve(snap.local,snap.model,std::span{&small,1}).result==Result::applied);
    CK(mag(sub(at(snap.model[2]),at(original.model[2])))<.003);
    snap=original;auto capped=aim;capped.max_degrees=15;capped.target={10,1.76f,0};
    CK(plan->solve(snap.local,snap.model,{},capped).result==Result::applied);
    const auto f=sub(snap.model[13].transform_point({0,0,-1}),at(snap.model[13]));
    CK(near(f.z,-.965926f)); // explicit 15 degree limit
    auto out=anchors; out[0].target={21,20,-100};
    snap=original;
    r=plan->solve(snap.local,snap.model,out,aim);
    CK(r.result==Result::clamped&&r.max_target_error_m>90);
    CK(mag(sub(at(snap.model[3]),at(snap.model[1])))<.92f);
    snap=original;out[0]=anchors[0];out[1].upper=7;out[1].lower=8;out[1].end=9;
    CK(plan->solve(snap.local,snap.model,out).result==Result::unsupported&&same(snap,original));
    snap=original;out=anchors;out[2].lower=13;
    CK(plan->solve(snap.local,snap.model,out).result==Result::unsupported&&same(snap,original));
    snap=original;out=anchors;out[2].pole={0,0,0};
    CK(plan->solve(snap.local,snap.model,out).result==Result::unsupported&&same(snap,original));
    snap=original;out=anchors;out[3].weight=std::nanf("");
    CK(plan->solve(snap.local,snap.model,out).result==Result::unsupported&&same(snap,original));
    snap=original;auto badAim=aim;badAim.target=at(original.model[13]);
    CK(plan->solve(snap.local,snap.model,anchors,badAim).result==Result::unsupported&&same(snap,original));
    B[1].bind_pose.scale={1.5f,1,1};
    snap=sample(B);const auto untouched=snap;
    CK(plan->solve(snap.local,snap.model,anchors).result==Result::unsupported&&same(snap,untouched));
    B=bones();B[0].parent=5;CK(!Plan::create(B));
}
int main(){verify();std::cout<<"CONTACT_POSE_CORE_OK feet=2 hands=2 capped_gaze=1 edge_cases=9\n";}

