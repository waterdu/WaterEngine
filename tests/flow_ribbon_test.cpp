#include "waterengine/lua_host.hpp"
#include "waterengine/vfx/flow_ribbon.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
int main(int argc,char** argv) {
    using namespace waterengine::vfx;
    const auto near=[](float a,float b){return std::abs(a-b)<.0001f;};
    FlowRibbon a;
    a.points={{{0,0,0},20,100},{{100,0,0},20,100},{{100,0,300},60,40}};
    const auto g=build_flow_mesh(a);
    if(g.vertices.size()!=12 || g.indices.size()!=24 || !near(g.length_m,4) ||
       !near(g.vertices[4].uv[0],.25f) || !near(g.vertices.back().local[0],.4f))return 1;
    {
        FlowRibbon v=a;
        if(v.volume.enabled)return 11;
        const auto vg=build_flow_volume_mesh(v,1.5f);
        if(vg.vertices.size()!=18 || vg.indices.size()!=36 || !near(vg.length_m,4) ||
           !near(vg.vertices[6].uv[0],.25f) || vg.vertices[8].local[1]!=1.f)return 11;
    }
    a.speed_cm_sec=100;
    if(!near(flow_phase(a,4,60),.25f)||!near(flow_phase(a,4,280),1)||
       !near(flow_phase(a,4,60,2.f),.5f)||!near(flow_phase(a,4,0),0))return 2;
    a.loop=true;
    if(!near(flow_phase(a,4,300),.25f)||!near(flow_phase(a,4,60,-1.f),.75f))return 3;
    for(const auto& v:g.vertices)for(float x:v.pos)if(!std::isfinite(x))return 4;
    a.points[1]=a.points[0];
    if(!build_flow_mesh(a).vertices.empty())return 5;
    a.points[1].cm={100000,100000,100000};
    if(validate_flow_path(a.points).empty()||argc!=2)return 6;
    std::ifstream input(argv[1],std::ios::binary);
    if(!input)return 7;
    std::ostringstream script;script<<input.rdbuf();
    waterengine::script::LuaHost h;h.register_flow_ribbon("relay");
    const auto load=h.load_chunk("flow_ribbon_contract",script.str());
    if(!load.ok){std::cerr<<load.error;return 8;}
    const auto run=h.eval_runner_update({},{});
    if(!run.ok){std::cerr<<run.error;return 9;}
    const auto& q=h.ui_frame().flow_ribbons;
    if(q.size()!=1||q[0].preset!="relay"||q[0].tick!=90||!q[0].phase||
        !near(*q[0].phase,.4f)||q[0].speed_m_sec||q[0].points.size()!=2||
        q[0].points[0].cm[0]!=-124||q[0].points[0].width_cm!=20||
        q[0].points[1].width_cm!=32||q[0].points[0].opacity_percent!=80)return 10;
    std::cout<<"FLOW_RIBBON_CONTRACT_OK geometry,arc_length,repeat,independent_step,lua_rollback\n";
}