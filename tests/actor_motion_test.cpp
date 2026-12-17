#include "waterengine/runner/actor_motion.hpp"
#include "waterengine/runner/melee_surface.hpp"
#include "waterengine/runner/projectile_surface.hpp"
#include "waterengine/runner/projectile_atlas.hpp"
#include <iostream>
using namespace waterengine::runner;
int main() {
    we_match_frame_v1 frame{};
    frame.tick=80; frame.round=2;
    we_match_motion_v1 motion{sizeof(we_match_motion_v1),80,2,0,
        {{12000,18000,WE_MOTION_AIR,WE_MOTION_HAS_HEIGHT|WE_MOTION_HAS_FACING|WE_MOTION_HAS_LOCOMOTION,4,8},
         {0,0,WE_MOTION_UNKNOWN,WE_MOTION_HAS_HEIGHT,0,0}}};
    if (!valid_motion_frame(motion,frame)) return 1;
    if (render_locomotion(WE_POSE_IDLE,&motion.actors[0])!=WE_MOTION_AIR ||
        render_locomotion(WE_POSE_WALK,&motion.actors[1])!=WE_MOTION_UNKNOWN ||
        render_locomotion(WE_POSE_HIT,&motion.actors[0])!=WE_MOTION_UNKNOWN ||
        render_locomotion(WE_POSE_CAST,&motion.actors[0])!=WE_MOTION_UNKNOWN ||
        render_locomotion(WE_POSE_KO,&motion.actors[0])!=WE_MOTION_UNKNOWN ||
        render_locomotion(WE_POSE_IDLE,nullptr)!=WE_MOTION_UNKNOWN) return 2;
    const auto rejects=[&](auto modify) {
        auto bad=motion;
        modify(bad);
        return !valid_motion_frame(bad,frame);
    };
    if (!rejects([](auto& a){--a.tick;}) || !rejects([](auto& a){--a.round;}) ||
        !rejects([](auto& a){a.struct_size-=4;}) || !rejects([](auto& a){a.reserved=1;}) ||
        !rejects([](auto& a){a.actors[0].yaw_centidegrees=18001;}) ||
        !rejects([](auto& a){a.actors[0].motion_tick=81;}) ||
        !rejects([](auto& a){a.actors[0].flags|=64;}) ||
        !rejects([](auto& a){a.actors[0].locomotion=WE_MOTION_COUNT;}) ||
        !rejects([](auto& a){a.actors[1].flags|=WE_MOTION_GROUNDED;}) ||
        !rejects([](auto& a){a.actors[0].y=-60000001;})) return 3;
    motion.actors[0]={0,0,WE_MOTION_RUN,WE_MOTION_HAS_LOCOMOTION|WE_MOTION_GROUNDED,6,1};
    if (!valid_motion_frame(motion,frame) || render_locomotion(WE_POSE_WALK,&motion.actors[0])!=WE_MOTION_RUN)
        return 4;
    we_match_visual_v1 visual{};
    visual.action_tick[0]=8;
    if (read_action_age(&visual,0,WE_POSE_ATTACK,frame)) return 5;
    visual.flags[0]=WE_VISUAL_ACTION_TICK_AUTHORITATIVE;
    if (read_action_age(&visual,0,WE_POSE_ATTACK,frame)!=8 || read_action_age(&visual,0,WE_POSE_WALK,frame) ||
        read_action_age(&visual,0,WE_POSE_KO,frame) || read_action_age(&visual,1,WE_POSE_ATTACK,frame)) return 6;
    visual.action_tick[0]=81;
    if (read_action_age(&visual,0,WE_POSE_ATTACK,frame)) return 7;
    visual.action_tick[0]=0;
    if (read_action_age(&visual,0,WE_POSE_CAST,frame)!=0) return 8;
    frame.phase=WE_MATCH_P2_WIN;
    if (read_action_age(&visual,0,WE_POSE_CAST,frame)) return 9;

    frame.phase=WE_MATCH_FIGHTING;
    we_match_melee_v1 melee{};
    melee.struct_size=sizeof(melee); melee.round=frame.round; melee.tick=frame.tick;
    auto& m=melee.actors[1];
    m={WE_MELEE_HAS_PRISM|WE_MELEE_ACTIVE,12,20,1,20,23,
       5200,10500,-1250,0,0,0,16384,14000,14000,3200,8};
    visual.action_serial[1]=m.action_serial;
    visual.action_tick[1]=m.action_tick;
    visual.flags[1]=WE_VISUAL_ACTION_TICK_AUTHORITATIVE;
    if (!valid_melee_frame(melee,frame) || !active_melee_surface(m,visual,1,1) ||
        active_melee_surface(m,visual,0,1) || active_melee_surface(m,visual,1,3)) return 10;
    ++visual.action_serial[1];
    if (active_melee_surface(m,visual,1,1)) return 11;
    --visual.action_serial[1];
    ++visual.action_tick[1];
    if (active_melee_surface(m,visual,1,1)) return 12;
    const auto bad_surface=[&](auto change) {
        auto invalid=melee;
        change(invalid);
        return !valid_melee_frame(invalid,frame);
    };
    if (!bad_surface([](auto& x){--x.tick;}) ||
        !bad_surface([](auto& x){++x.round;}) ||
        !bad_surface([](auto& x){x.actors[1].action_tick=19;}) ||
        !bad_surface([](auto& x){x.actors[1].action_tick=23;}) ||
        !bad_surface([](auto& x){x.actors[1].action_slot=0;}) ||
        !bad_surface([](auto& x){x.actors[1].qw=0;}) ||
        !bad_surface([](auto& x){x.actors[1].radius_z=-1;}) ||
        !bad_surface([](auto& x){x.actors[1].sides=7;})) return 13;
    m.action_tick=23; m.flags=WE_MELEE_HAS_PRISM;
    if (!valid_melee_frame(melee,frame) || active_melee_surface(m,visual,1,1)) return 14;
    frame.phase=WE_MATCH_P2_WIN;
    if (valid_melee_frame(melee,frame)) return 15;
    frame.phase=WE_MATCH_FIGHTING;
    we_match_projectiles_v1 projectiles{sizeof(we_match_projectiles_v1),80,2,2,
        {{1,8,12,0,60,120,27000,1850,-3600,700,0,480},
         {1,8,12,1,60,120,26000,2050,-3600,720,0,500}}};
    if (!valid_projectile_frame(projectiles,frame)) return 16;
    const auto bad_projectile=[&](auto change) {
        auto bad=projectiles;change(bad);
        return !valid_projectile_frame(bad,frame);
    };
    if (!bad_projectile([](auto& x){x.struct_size-=1;}) ||
        !bad_projectile([](auto& x){++x.tick;}) ||
        !bad_projectile([](auto& x){--x.round;}) ||
        !bad_projectile([](auto& x){x.count=WE_PROJECTILE_MAX+1;}) ||
        !bad_projectile([](auto& x){x.live[0].owner=0;}) ||
        !bad_projectile([](auto& x){x.live[0].skill_slot=65536;}) ||
        !bad_projectile([](auto& x){x.live[0].born_tick=81;}) ||
        !bad_projectile([](auto& x){x.live[0].expires_tick=80;}) ||
        !bad_projectile([](auto& x){x.live[0].y=-30000001;}) ||
        !bad_projectile([](auto& x){x.live[1].member=0;})) return 17;
    frame.phase=WE_MATCH_P1_WIN;
    if (valid_projectile_frame(projectiles,frame)) return 18;
    projectiles.count=0;
    if (!valid_projectile_frame(projectiles,frame)) return 19;
    std::array<char,33> png{char(137),80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,2,0,0,0,0,char(128),8,6};
    if (const auto size=projectile_atlas_size({png.data(),png.size()});size.w!=512 || size.h!=128) return 20;
    png[16]=1;
    if (projectile_atlas_size({png.data(),png.size()}).w) return 21;
    png[16]=0;png[25]=2;
    if (projectile_atlas_size({png.data(),png.size()}).w) return 22;
    std::cout<<"ACTOR_MOTION_CONTRACT_OK\n";
}
