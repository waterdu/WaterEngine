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
        q.loop || !q.pbr || accepted.scene_models[1].id!=14 || accepted.scene_models[1].model!=1) return 6;
    std::cout<<"SCENE_MODELS_BINDING_OK dense=2 same_model_different_instance=1 retain_on_bad=1 negative=18\n";
}
