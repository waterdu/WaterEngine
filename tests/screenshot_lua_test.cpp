#include "waterengine/lua_host.hpp"

#include <fstream>
#include <iostream>
#include <sstream>

static bool run_script(waterengine::script::LuaHost& host, const std::string& source) {
    const auto loaded = host.load_chunk("screenshot_tests", source);
    if (!loaded.ok) { std::cerr << loaded.error << '\n'; return false; }
    const auto run = host.eval_runner_update({}, {});
    if (!run.ok) { std::cerr << run.error << '\n'; return false; }
    return true;
}

int main(int argc, char** argv) {
    if (argc != 2) return 1;
    std::ifstream script(argv[1], std::ios::binary);
    if (!script) return 2;
    std::ostringstream buffer;
    buffer << script.rdbuf();
    const auto source = buffer.str();

    waterengine::script::LuaHost unsupported;
    if (!run_script(unsupported, source)) return 3;
    if (unsupported.take_screenshot_request().has_value()) return 4;

    waterengine::script::LuaHost supported;
    supported.set_screenshot_supported(true);
    if (!run_script(supported, source)) return 5;
    const auto request = supported.take_screenshot_request();
    if (!request || *request != "postcard.png") return 6;
    if (supported.take_screenshot_request().has_value()) return 7;

    waterengine::script::LuaHost styled;
    styled.set_screenshot_supported(true);
    if (!run_script(styled, R"(
        function on_runner_update()
            local ok, err = engine.request_screenshot("framed.png", {
                caption = "Postcard 2026", border_percent = 3, band_percent = 14,
                border_rgb = 16777215, band_rgb = 1053720, caption_rgb = 16777215
            })
            assert(ok == true and err == nil)
        end
    )")) return 8;
    const auto style = styled.take_screenshot_style();
    if (!style.framed || style.caption != "Postcard 2026" || style.border_percent != 3 ||
        style.band_percent != 14 || style.border_rgb != 0xffffffu || style.band_rgb != 0x101418u) return 9;
    std::cout << "SCREENSHOT_LUA_OK\n";
    return 0;
}