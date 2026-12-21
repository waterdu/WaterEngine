#include "waterengine/lua_host.hpp"

#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>

int main(int argc, char** argv) {
    if (argc != 2 && argc != 3) return 1;
    std::ifstream script(argv[1], std::ios::binary);
    if (!script) return 2;
    std::ostringstream source;
    source << script.rdbuf();
    waterengine::script::LuaHost host;
    if (argc == 3) host.set_data_root(argv[2]);
    const auto loaded = host.load_chunk("text_texture_tests", source.str());
    if (!loaded.ok) { std::cerr << loaded.error << '\n'; return 3; }
    const auto run = host.eval_runner_update({}, {});
    if (!run.ok) { std::cerr << run.error << '\n'; return 4; }
    if (host.text_texture_count() != 1) return 5;
    const auto* slot = host.text_texture(2);
    if (!slot || slot->width <= 0 || slot->height <= 0 || slot->text != "KEEP" ||
        slot->rgba.size() != size_t(slot->width) * size_t(slot->height) * 4) return 6;
    const auto& layers = host.audio_layers();
    if (!layers.active || layers.fade_ms != 200 || layers.layers.size() != 2) return 7;
    if (layers.layers.size() != 2) return 8;
    bool base_ok = false, battle_ok = false;
    for (const auto& layer : layers.layers) {
        if (layer.id == "music.base" && layer.volume == 1.0f) base_ok = true;
        if (layer.id == "music.battle" && layer.volume == 0.25f) battle_ok = true;
    }
    if (!base_ok || !battle_ok) return 8;
    const auto& frame = host.ui_frame();
    if (frame.text_cards.size() != 1 || frame.text_cards[0].id != 1 ||
        frame.text_cards[0].texture != 2 || !frame.text_cards[0].billboard ||
        frame.text_cards[0].visible != true || frame.text_cards[0].width_cm != 180.f ||
        frame.text_cards[0].height_cm != 60.f ||
        std::abs(frame.text_cards[0].opacity - 0.8f) > 1e-4f) return 9;
    if (frame.commands.size() != 1 ||
        frame.commands[0].kind != waterengine::script::UiCommand::Kind::image ||
        frame.commands[0].asset != "text:2") return 10;
    std::cout << "TEXT_TEXTURE_AND_LAYERS_OK\n";
    return 0;
}