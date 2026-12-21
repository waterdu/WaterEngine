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
    const auto loaded = host.load_chunk("first_person_tests", source.str());
    if (!loaded.ok) { std::cerr << loaded.error << '\n'; return 3; }
    waterengine::script::RunnerInput input;
    input.look_dx = 3.0f;
    input.move_forward = true;
    const auto run = host.eval_runner_update({}, input);
    if (!run.ok) { std::cerr << run.error << '\n'; return 4; }
    const auto& frame = host.ui_frame();
    if (!frame.first_person) return 5;
    const auto& fp = *frame.first_person;
    if (std::abs(fp.fov_deg - 68.0f) > 1e-4f || !fp.capture_mouse || !fp.capture_keys) return 6;
    if (std::abs(fp.eye.x) > 0.1f || fp.eye.z >= 2.0f) return 7;
    if (fp.target.z >= fp.eye.z) return 8;
    std::cout << "FIRST_PERSON_LUA_OK\n";
    return 0;
}