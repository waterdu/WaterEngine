#ifdef NDEBUG
#undef NDEBUG
#endif
#include "waterengine/animation/character_stage.hpp"
#include <array>
#include <cassert>
#include <cstring>
#include <cmath>
using namespace waterengine::animation;
using namespace waterengine::animation::stage;
int main(){
    std::array<Bone,3> rest{};rest[1].parent=0;rest[2].parent=1;rest[2].bind_pose.translation={0,1,0};
    std::vector<BoneTracks> a(3),b(3);
    a[1].translation.keys={{{0},{0,0,0}},{{2},{2,0,0}}};
    b[1].translation.keys={{{0},{0,0,0}},{{1},{0,2,0}}};
    a[0].translation.keys={{{0},{0,0,0}},{{2},{0,0,2}}};
    b[0].translation.keys={{{0},{0,0,0}},{{1},{7,0,0}}};
    auto sa=Skeleton::create(rest,2,std::move(a));
    auto sb=Skeleton::create(rest,1,std::move(b));
    assert(sa&&sb);
    std::vector<AnimClip> clips;
    clips.push_back({"walk",std::move(*sa),2});
    clips.push_back({"canter",std::move(*sb),1});
    auto player=AnimPlayer::create(rest,std::move(clips));
    assert(player);
    constexpr std::array<float,3> upper{0,1,1};
    GaitClock t{};t.tick=60;t.blend_percent=50;t.loop=false;
    auto q=gait_query(*player,0,1,t,upper);
    assert(q && q->previous_seconds==1. && q->current_seconds==.5 && q->blend_alpha==.5f);
    std::array<LocalPose,3> locals{};std::array<Affine3x4,3> world{},again{};
    assert(player->evaluate(*q,locals,world));
    const auto hand=world[2].transform_point({});
    assert(std::abs(hand.x-.5f)<.0001f && std::abs(hand.y-1.5f)<.0001f && std::abs(hand.z-1.f)<.0001f);
    t.phase_ticks=30;
    auto later=gait_query(*player,0,1,t,upper);
    assert(later&&player->evaluate(*later,locals,again));
    assert(std::memcmp(world.data(),again.data(),sizeof world)!=0);
    assert(player->evaluate(*q,locals,again));
    assert(std::memcmp(world.data(),again.data(),sizeof world)==0);
    t.phase_ticks=0;t.tick=63;t.hold_stride=4;
    auto far=gait_query(*player,0,1,t,upper);
    assert(far && far->previous_seconds==1.);
    t.hold_stride=3;
    assert(!gait_query(*player,0,1,t,upper));
    t.hold_stride=1;
    assert(!gait_query(*player,0,{},t));
    assert(!gait_query(*player,0,5,t));
    std::array<float,3> bad{0,1,1.3f};
    assert(!gait_query(*player,0,1,t,bad));
    std::array<Vec3,9> slack{};
    assert(make_rein({0,2,0},{2,2,0},.25,slack));
    assert(slack[0].y==2 && slack[4].y==1.75 && slack.back().x==2);
    assert(!make_rein({1,1,1},{1,1,1},1,slack));
    assert(!make_rein({0,0,0},{41,0,0},0,slack));
}
