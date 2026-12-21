#include "waterengine/lua_host.hpp"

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
    const auto loaded = host.load_chunk("camera_projection_tests", source.str());
    if (!loaded.ok) {
        std::cerr << loaded.error << '\n';
        return 3;
    }
    const auto run = host.eval_runner_update({}, {});
    if (!run.ok) {
        std::cerr << run.error << '\n';
        return 4;
    }
    std::cout << "CAMERA_PROJECTION_LUA_OK\n";
    return 0;
}