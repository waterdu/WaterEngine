#include "waterengine/ui/surface_ui.hpp"
#include <fstream>
#include <iostream>
#include <sstream>

using namespace waterengine::ui;

int main(int argc,char** argv) {
    if (argc!=2) return 1;
    std::ifstream file(argv[1],std::ios::binary);
    if (!file) return 2;
    std::ostringstream content;
    content << file.rdbuf();
    waterengine::script::LuaHost host;
    host.register_ui_image("ui/atlas");
    const auto loaded=host.load_chunk("surface_ui_fixture",content.str());
    if (!loaded.ok) {std::cerr << loaded.error << '\n'; return 3;}
    SurfaceUi ui;
    ui.set_metrics({1,720,1280,{24,52,20,70}});
    const auto tick=[&]{
        waterengine::script::RunnerInput input;
        ui.apply_next(input);
        const auto evaluated=host.eval_runner_update({},input);
        if (!evaluated.ok) std::cerr << evaluated.error << '\n';
        ui.set_frame(host.ui_frame());
        return evaluated.ok;
    };
    const auto box=[&](uint32_t id){
        for (const auto& target:ui.snapshot().hits) if (target.id==id) return target.bounds;
        return Rect{};
    };
    const auto center=[](Rect at){return Point{at.x+at.w*.5f,at.y+at.h*.5f};};
    if (!tick() || ui.snapshot().frame.locale!="ja-JP" || !visible(box(239)) ||
        visible(box(211)) || ui.snapshot().frame.regions.size()!=2) return 4;
    const auto painted=ui.snapshot().stamp;
    const auto at=center(box(239));
    if (ui.pointer({painted,0,PointerPhase::down,at})!=PointerResult::consumed ||
        !tick() || ui.snapshot().stamp!=painted || !tick() ||
        ui.pointer({painted,0,PointerPhase::up,at})!=PointerResult::consumed ||
        !tick() || host.runner_menu().rows!=std::vector<std::string>{"Activations: 1, id: 239"}) return 5;

    if (!ui.move_focus(Direction::down) || !tick() || !visible(box(211)) ||
        !ui.confirm() || !tick() || host.runner_menu().rows!=std::vector<std::string>{"Activations: 2, id: 211"})
        return 6;
    if (!ui.set_metrics({2,1920,720,{80,26,50,30}}) || !tick() || !visible(box(211)) ||
        ui.pointer({painted,0,PointerPhase::down,at})!=PointerResult::stale ||
        host.runner_menu().rows!=std::vector<std::string>{"Activations: 2, id: 211"})
        return 7;
    std::cout << "SURFACE_LUA_OK locale=ja-JP script_fed_regions=2 atlas_id=ui/atlas "
        "activation_once=239,211 old_generation_ignored post_rotation_offsets_kept\n";
    return 0;
}