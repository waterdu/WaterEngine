#pragma once
#include "runner_presentation.hpp"
#include "waterengine/lua_host.hpp"
#include "waterengine/runner/match_module.h"
#include <functional>
#include <jni.h>

namespace waterengine::runner::android {

using Tick = std::function<void(const we_match_input_v1&, const script::RunnerInput&)>;
using Flow = std::function<const script::RunnerState&()>;

class ActivityBinding {
public:
    ActivityBinding(JNIEnv* env, jobject activity, jlong ui_session);
    ~ActivityBinding();
    ActivityBinding(const ActivityBinding&) = delete;
    ActivityBinding& operator=(const ActivityBinding&) = delete;
};

void run(script::LuaHost& host, const Tick& tick, const Flow& flow,
         const we_match_frame_v1* frame, const Presentation* presentation,
         const VisualSelection& visuals, const std::filesystem::path& controls, bool frame_rate_overlay);

} // namespace waterengine::runner::android
