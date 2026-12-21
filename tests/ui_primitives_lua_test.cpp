#include "waterengine/lua_host.hpp"

#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>

int main(int argc, char** argv) {
    if (argc != 2) return 1;
    std::ifstream script(argv[1], std::ios::binary);
    if (!script) return 2;
    std::ostringstream source;
    source << script.rdbuf();
    waterengine::script::LuaHost host;
    const auto loaded = host.load_chunk("ui_primitives_tests", source.str());
    if (!loaded.ok) { std::cerr << loaded.error << '\n'; return 3; }
    const auto run = host.eval_runner_update({}, {});
    if (!run.ok) { std::cerr << run.error << '\n'; return 4; }
    const auto& frame = host.ui_frame();
    if (frame.commands.size() != 3) return 5;
    using Kind = waterengine::script::UiCommand::Kind;
    const auto& line = frame.commands[0];
    if (line.kind != Kind::polyline || line.points.size() != 3 || !line.closed ||
        std::abs(line.line_width - 3.0f) > 1e-5f || !line.fill_color.has_value()) return 6;
    const auto& circle = frame.commands[1];
    if (circle.kind != Kind::circle || std::abs(circle.end_deg - 270.0f) > 1e-4f ||
        !circle.fill_color.has_value()) return 7;
    const auto& polygon = frame.commands[2];
    if (polygon.kind != Kind::polygon || polygon.points.size() != 3 ||
        !polygon.stroke.has_value() || std::abs(polygon.line_width - 4.0f) > 1e-5f) return 8;
    std::cout << "UI_PRIMITIVES_LUA_OK\n";
    return 0;
}