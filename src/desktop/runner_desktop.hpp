#pragma once

#include "waterengine/runner/match_module.h"
#include "waterengine/runner/render_profile.hpp"
#include "waterengine/lua_host.hpp"
#include "../script/runner_presentation.hpp"
#include "touch_preview.hpp"
#include <filesystem>
#include <optional>
#include <functional>
#include <string>
#include <vector>

namespace waterengine::script { class LuaHost; struct RunnerInput; }

namespace desktop {

struct AuthorUiDesktop {
    std::filesystem::path output;
    std::string review_build;
    bool start_touch=false;
};

struct RunnerReplayPointer {
    enum class Kind { move, down, up, wheel, touch_down, touch_move, touch_up,
                      key_up, key_down, key_left, key_right, key_tab, key_confirm };
    unsigned step{};
    Kind kind = Kind::move;
    unsigned x{},y{}; // units of 1/10,000 of the logical window
    float wheel_y{},wheel_x{}; // SDL wheel units
    unsigned finger=1; // UI fixture touch contacts only
};

struct RunnerPhysicalEvent {
    enum class Kind { press,release,look,wheel };
    unsigned step{};
    Kind kind{};
    std::string key;
    float x{},y{};
    std::array<float,2> wheel_pos{5000,5000};
};

struct RunnerReplayCapture {
    std::filesystem::path directory;
    unsigned stride = 2;
    unsigned first_step = 0;
    unsigned max_images = 10000;
    bool audio = false;
    std::vector<RunnerReplayPointer> pointers;
    std::vector<RunnerPhysicalEvent> physical;
};

struct ProjectDesktopControls {
    std::array<std::string,4> move;
    std::array<std::vector<std::string>,9> buttons;
    std::array<uint16_t,4> direction_buttons{}; // local axes, separate from camera-relative world x/z
    struct DoubleTapBinding { std::string key; uint16_t pulse{},edge{}; };
    std::vector<DoubleTapBinding> double_tap;
    uint8_t double_tap_window=18;
};

struct RunnerScreenPlayers {
    std::array<std::optional<float>,4> legacy;
    std::array<std::optional<waterengine::script::RunnerHudPoint>,2> head;
    std::array<std::optional<waterengine::script::RunnerHudBox>,2> body;
    std::array<bool,2> head_visible_depth{};
};

struct RunnerWindowResult {
    unsigned frames = 0;
    std::string error;
};

// smoke=true creates a hidden window and returns after three submitted frames.
RunnerWindowResult run_project_window(const std::string& title, int width, int height,
                                      waterengine::script::LuaHost& host,
                                      const std::function<void(we_match_input_v1&, const waterengine::script::RunnerInput&)>& tick,
                                      const we_match_frame_v1* native_frame,
                                      const waterengine::runner::Presentation* presentation,
                                      const waterengine::runner::VisualSelection& visuals, bool smoke, bool flow,
                                      const bool* replay_done, const RunnerReplayCapture* capture = nullptr, RunnerScreenPlayers* screen = nullptr,
                                      const std::filesystem::path* frame_timing_path = nullptr,
                                      const ProjectDesktopControls* desktop_controls = nullptr,
                                      const std::filesystem::path& window_icon = {},
                                      bool frame_rate_overlay = false, bool paced_fps_replay = false,
                                      const waterengine::runner::touch_preview::Layout* phone_layout = nullptr,
                                      const waterengine::script::RunnerState* phone_flow = nullptr,
                                      waterengine::runner::RenderProfile render_profile = waterengine::runner::RenderProfile::legacy,
                                      const AuthorUiDesktop* author_ui = nullptr);

} // namespace desktop
