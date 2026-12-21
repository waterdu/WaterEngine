#include "waterengine/lua_host.hpp"
#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
int main(int argc,char** argv) {
    if (argc!=2) return 1;
    std::ifstream script(argv[1],std::ios::binary);
    if (!script) return 2;
    std::ostringstream source; source<<script.rdbuf();
    waterengine::script::LuaHost host;
    host.register_flow_ribbon("test_rein");
    const auto loaded=host.load_chunk("scene_models_tests",source.str());
    if (!loaded.ok) { std::cerr<<loaded.error<<'\n'; return 3; }
    const auto run=host.eval_runner_update({},{});
    if (!run.ok) { std::cerr<<run.error<<'\n'; return 4; }
    const auto& accepted=host.ui_frame();
    if (accepted.preview_arena!="any_registered_level" ||
        accepted.preview_fighter || accepted.scene_models.size()!=2) return 5;
    const auto& q=accepted.scene_models.front();
    if (q.id!=13 || q.model!=1 || q.x!=-3 || q.y!=.25f || std::abs(q.z+2.8f)>.001f ||
        q.yaw_deg!=135 || std::abs(q.scale-.7f)>.001f || q.clip!="idle" || q.tick!=91 ||
        q.pitch_deg!=12 || q.roll_deg!=-8 || q.tint_rgb!=16744448u || !q.visible ||
        q.loop || !q.pbr || accepted.scene_models[1].id!=14 || accepted.scene_models[1].model!=1) return 6;
    const auto& layer=accepted.scene_models[1].stage_pose;
    if(q.stage_pose || !layer || layer->layer_clip!="Canter" || layer->phase_ticks!=-7 ||
       layer->blend_percent!=65 || layer->speed_percent!=90 || layer->far_stride!=4 ||
       layer->far_distance_cm!=600 || layer->phase_lock || layer->weights.size()!=2 ||
       layer->weights.front().bone!="Pony.Spine" || layer->weights.front().percent!=75) return 10;
    if(!layer->contacts||layer->contacts->limbs.size()!=1||!layer->contacts->aim||
       layer->contacts->limbs.front().weight_percent!=89||layer->contacts->limbs.front().target.bone!="Plant.L"||
       !layer->contacts->limbs.front().tip_axis||layer->contacts->limbs.front().target.point.y!=0.1f||
       layer->contacts->aim->max_degrees!=35||layer->contacts->aim->forward.z!=-1.f) return 12;
    const auto& mounted=accepted.scene_models[1];
    if(!mounted.stage_socket || mounted.stage_socket->parent!=13 || mounted.stage_socket->bone!="Saddle" ||
       !mounted.stage_socket->inherit_rotation || mounted.stage_links.size()!=1 ||
       mounted.stage_links.front().preset!="test_rein" || mounted.stage_links.front().samples!=12 ||
       mounted.stage_links.front().sag_cm!=14) return 11;
    waterengine::script::LuaHost timeline_host;
    const auto track=timeline_host.load_chunk("p0_effect_timeline",R"(
        local function cue(id) return {id=id,at=34,effect="flash_a",x=1,y=2,z=3,gain=.5} end
        local function set(opts)
            return engine.set_ui_frame({{kind="rect",x=0,y=0,w=1,h=1,color="#00000000"}},true,opts)
        end
        function on_runner_update(_, _input)
            assert(set({preview_arena="chamber",preview_paused=true,
                vfx_timeline={tick=36,reduced_flash=true,cues={cue(1)}}}))
            local bad={
                {tick=36,cues={cue(1),cue(1)}},
                {tick=36,cues={[2]=cue(2)}},
                {tick=-1,cues={cue(1)}},
                {tick=36,cues={cue(1)},extra=true},
                {tick=36,cues={cue(1)},reduced_flash=1}
            }
            for _, t in ipairs(bad) do
                local ok,err=set({preview_arena="chamber",vfx_timeline=t})
                assert(not ok and err=="invalid_vfx_timeline")
            end
            local ok,err=set({vfx_timeline={tick=12,cues={}}})
            assert(not ok and err=="invalid_vfx_timeline")
        end
    )");
    if(!track.ok){ std::cerr<<track.error<<'\n'; return 7; }
    const auto sampled=timeline_host.eval_runner_update({}, {});
    if(!sampled.ok){ std::cerr<<sampled.error<<'\n'; return 8; }
    const auto& timeline=timeline_host.ui_frame().vfx_timeline;
    if(!timeline || !timeline->reduced_flash || timeline->count!=1 || timeline->tick!=36 ||
        timeline->cues[0].position.y!=2 || timeline->cues[0].at!=34) return 9;
    std::cout<<"SCENE_MODELS_BINDING_OK dense=2 same_model_different_instance=1 retain_on_bad=1 negative=18\n";
}
