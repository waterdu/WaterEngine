#include "android_window.hpp"
#include "android_ui_packet.hpp"

#include <android/log.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <stdexcept>
#include <thread>
#include <vector>

namespace waterengine::runner::android {
namespace {
struct UiSession {
    std::mutex mutex;
    ui::SurfaceUi controller;
    bool dirty = true;
};

std::mutex sessions_mutex;
std::unordered_map<jlong,std::shared_ptr<UiSession>> sessions;
jlong next_session=1; // protected by sessions_mutex
std::shared_ptr<UiSession> ui_session(jlong token) {
    const std::lock_guard lock(sessions_mutex);
    const auto it=sessions.find(token);
    return it==sessions.end() ? nullptr : it->second;
}

struct Activity {
    JNIEnv* env = nullptr;
    jobject view = nullptr;
    std::shared_ptr<UiSession> ui;
};
thread_local Activity android_activity;

std::string utf8(const std::filesystem::path& p) {
    const auto bytes = p.u8string();
    return {bytes.begin(), bytes.end()};
}

class Bridge {
public:
    explicit Bridge(Activity a) : env(a.env), view(a.view) {
        if (!env || !view) throw std::runtime_error("Android Activity is not attached");
        const auto cls = env->GetObjectClass(view);
        auto method = [&](const char* name, const char* signature) {
            const auto id = env->GetMethodID(cls, name, signature);
            if (!id || env->ExceptionCheck()) {
                env->ExceptionClear();
                throw std::runtime_error(std::string("missing Android Activity method ") + name);
            }
            return id;
        };
        poll = method("pollRunnerInput", "()J");
        init = method("configureProject", "(Ljava/lang/String;[Ljava/lang/String;[Ljava/lang/String;[Ljava/lang/String;[Ljava/lang/String;Z)V");
        scene = method("setSceneContent", "([Ljava/lang/String;[I[Ljava/lang/String;Ljava/lang/String;[I[Ljava/lang/String;Ljava/lang/String;)V");
        present = method("presentFrame", "([ILjava/lang/String;[Ljava/lang/String;[Ljava/lang/String;IZ[B)V");
        audio_mix = method("setProjectAudioMix", "(FFZ)V");
        audio = method("playProjectSound", "(Ljava/lang/String;F)V");
        animate = method("playProjectAnimation", "(ILjava/lang/String;I)V");
        env->DeleteLocalRef(cls);
        cls_string = env->FindClass("java/lang/String");
        if (!cls_string || env->ExceptionCheck()) error("String class");
        utf8_ctor = env->GetMethodID(cls_string, "<init>", "([BLjava/lang/String;)V");
        if (!utf8_ctor || env->ExceptionCheck()) error("String UTF-8 constructor");
        encoding = env->NewStringUTF("UTF-8");
    }

    ~Bridge() {
        env->DeleteLocalRef(encoding);
        env->DeleteLocalRef(cls_string);
    }

    uint64_t input() {
        const auto value = env->CallLongMethod(view, poll);
        if (env->ExceptionCheck()) error("input");
        return static_cast<uint64_t>(value);
    }

    void configure(const std::filesystem::path& controls, const Presentation* content,bool fps) {
        Locals locals(*this,32);
        std::vector<std::string> ids, files, image_ids, image_files;
        if (content) {
            for (const auto& [id,file] : content->audio) { ids.push_back(id); files.push_back(utf8(file)); }
            for (const auto& [id,file] : content->ui_images) { image_ids.push_back(id); image_files.push_back(utf8(file)); }
        }
        env->CallVoidMethod(view,init,string(utf8(controls)),strings(ids),strings(files),
                            strings(image_ids),strings(image_files),static_cast<jboolean>(fps));
        if (env->ExceptionCheck()) error("configure");
    }

    void set_scene(const Presentation* p, const VisualSelection& state) {
        Locals locals(*this,32);
        std::vector<std::string> models, clips;
        std::array<jint,3> scale{};
        std::string music,ambient_animation;
        std::array<jint,49> scene_env{};
        std::vector<std::string> radiance(2);

        if (p && state.active) {
            const auto& level = p->levels.at(state.level);
            models.push_back(utf8(level.model));
            music = level.bgm;
            ambient_animation=level.ambient_animation;
            if (level.environment) {
                const auto& e=*level.environment;
                scene_env[0]=1; scene_env[1]=e.key_rgb; scene_env[2]=e.fill_rgb;
                scene_env[3]=e.background_rgb; scene_env[4]=e.key_yaw_degrees;
                scene_env[5]=e.key_elevation_degrees; scene_env[6]=e.exposure_tenths_ev;
                if (e.pbr) {
                    scene_env[7]=1; scene_env[8]=e.pbr->key_lux;
                    scene_env[9]=e.pbr->ambient_lux; scene_env[10]=e.pbr->shadow_map_size;
                    scene_env[11]=static_cast<jint>(e.pbr->point_lights.size());
                    for (size_t i=0;i<e.pbr->point_lights.size();++i) {
                        const auto& l=e.pbr->point_lights[i]; const size_t j=12+i*6;
                        scene_env[j]=l.x_cm; scene_env[j+1]=l.y_cm; scene_env[j+2]=l.z_cm;
                        scene_env[j+3]=l.radius_cm; scene_env[j+4]=l.lumens; scene_env[j+5]=l.color_rgb;
                    }
                }
                if (e.sky_gradient) {
                    scene_env[36]=1; scene_env[37]=e.sky_gradient->zenith_rgb;
                    scene_env[38]=e.sky_gradient->horizon_rgb; scene_env[39]=e.sky_gradient->nadir_rgb;
                }
                if (e.distance_fog) {
                    scene_env[40]=1; scene_env[41]=e.distance_fog->start_cm;
                    scene_env[42]=e.distance_fog->end_cm; scene_env[43]=e.distance_fog->color_rgb;
                }
                scene_env[44]=e.mobile.max_point_lights;
                scene_env[45]=e.mobile.max_shadow_map_size;
                scene_env[46]=e.mobile.sky_max_face;
                scene_env[47]=e.mobile.reflection_max_face;
                if (e.radiance) {
                    radiance[0]=utf8(e.radiance->sky); radiance[1]=utf8(e.radiance->reflections);
                    scene_env[48]=e.radiance->reflection_intensity_lux;
                }
            }
            scale[0] = level.scale_percent;
            for (size_t i = 0; i < state.roster.size(); ++i) {
                const auto& role = p->characters.at(state.roster[i]);
                models.push_back(utf8(role.model));
                // Android renderer currently consumes the five base poses per actor.
                clips.insert(clips.end(),role.animations.begin(),role.animations.begin()+WE_POSE_KO+1);
                scale[i+1] = role.scale_percent;
            }
        }
        env->CallVoidMethod(view, scene, strings(models), ints(scale), strings(clips), string(music), ints(scene_env), strings(radiance), string(ambient_animation));
        if (env->ExceptionCheck()) error("scene");
    }

    void render(const script::LuaHost& host, const script::RunnerState& state,
                const we_match_frame_v1* frame,bool active,const std::array<jint,2>& poses,
                const std::optional<std::string>& ui_packet) {
        Locals locals(*this,32);
        std::array<jint,11> sim{};
        if (frame && active) {
            sim = {jint(frame->tick), jint(frame->round), jint(frame->phase),
                   frame->x[0], frame->z[0], frame->x[1], frame->z[1], jint(frame->hp[0]), jint(frame->hp[1]),
                   poses[0], poses[1]};
        }
        const auto& h = host.hud_state();
        const std::vector<std::string> hud{h.title,h.hp_text,h.mana_text,h.lock_badge,h.alert_text,h.disabled_text};
        const auto& m = host.runner_menu();
        std::vector<std::string> menu;
        if (!m.rows.empty()) {
            menu = {m.title, m.subtitle, m.footer};
            menu.insert(menu.end(),m.rows.begin(),m.rows.end());
        }
        std::string mode = state.mode;
        if (mode == "menu" && active && frame) mode = "versus";
        if (active && (state.paused || host.ui_frame().block_battle_controls)) mode = "paused";
        if (active && frame && frame->phase) mode = "result";
        env->CallVoidMethod(view, present, ints(sim), string(mode), strings(hud), strings(menu),
                            jint(m.selected),jboolean(m.show_hud),ui_packet ? bytes(*ui_packet) : nullptr);
        if (env->ExceptionCheck()) error("present");
    }

    void mix(const script::AudioMixState& state) {
        if (mix_ && *mix_==state) return;
        env->CallVoidMethod(view,audio_mix,jfloat(state.bgm),jfloat(state.sfx),jboolean(state.muted));
        if (env->ExceptionCheck()) error("audio mix");
        mix_=state;
    }

    void sound(std::string_view cue, float volume) {
        Locals locals(*this,8);
        env->CallVoidMethod(view, audio, string(cue), jfloat(volume));
        if (env->ExceptionCheck()) error("audio cue");
    }

    void animation(const script::AnimCueCommand& cue) {
        Locals locals(*this,8);
        env->CallVoidMethod(view, animate, jint(cue.actor_id), string(cue.clip_name), jint(cue.fade_ms));
        if (env->ExceptionCheck()) error("animation cue");
    }

private:
    struct Locals {
        Bridge& b;
        Locals(Bridge& value, int limit) : b(value) {
            if (b.env->PushLocalFrame(limit) < 0) b.error("JNI local frame");
        }
        ~Locals() { b.env->PopLocalFrame(nullptr); }
    };

    [[noreturn]] void error(const char* call) {
        env->ExceptionClear();
        throw std::runtime_error(std::string("Android bridge failed: ") + call);
    }

    jbyteArray bytes(std::string_view s) {
        const auto result = env->NewByteArray(jsize(s.size()));
        if (!result || env->ExceptionCheck()) error("UTF-8 bytes");
        if (!s.empty())
            env->SetByteArrayRegion(result,0,jsize(s.size()),reinterpret_cast<const jbyte*>(s.data()));
        if (env->ExceptionCheck()) error("UTF-8 byte copy");
        return result;
    }

    jstring string(std::string_view s) {
        const auto text_bytes=bytes(s);
        auto result = static_cast<jstring>(env->NewObject(cls_string,utf8_ctor,text_bytes,encoding));
        env->DeleteLocalRef(text_bytes);
        if (!result || env->ExceptionCheck()) error("UTF-8 text");
        return result;
    }

    jobjectArray strings(const std::vector<std::string>& source) {
        auto arr = env->NewObjectArray(jsize(source.size()), cls_string, nullptr);
        if (!arr || env->ExceptionCheck()) error("text array");
        for (size_t i=0;i<source.size();++i) {
            const auto item = string(source[i]);
            env->SetObjectArrayElement(arr,jsize(i),item);
            env->DeleteLocalRef(item);
        }
        if (env->ExceptionCheck()) error("text array elements");
        return arr;
    }

    template<size_t N>
    jintArray ints(const std::array<jint,N>& source) {
        auto arr = env->NewIntArray(jsize(N));
        if (!arr || env->ExceptionCheck()) error("integer array");
        env->SetIntArrayRegion(arr,0,jsize(N),source.data());
        if (env->ExceptionCheck()) error("integer array elements");
        return arr;
    }

    JNIEnv* env;
    jobject view;
    jclass cls_string{};
    jstring encoding{};
    jmethodID utf8_ctor{}, poll{}, init{}, scene{}, present{}, audio{}, audio_mix{}, animate{};
    std::optional<script::AudioMixState> mix_;
};

struct TrackedPose {
    uint32_t timer = 0;
    int kind = 0;
};

} // namespace

ActivityBinding::ActivityBinding(JNIEnv* env,jobject a,jlong token) {
    if (android_activity.view) throw std::runtime_error("nested Android runner");
    const auto session=ui_session(token);
    if (!session) throw std::runtime_error("Android UI session is not attached");
    android_activity = {env,a,session};
}
ActivityBinding::~ActivityBinding() { android_activity = {}; }

void run(script::LuaHost& host, const Tick& tick, const Flow& flow,
         const we_match_frame_v1* frame, const Presentation* presentation,
         const VisualSelection& visuals, const std::filesystem::path& controls, bool frame_rate_overlay) {
    if (frame && !presentation) throw std::runtime_error("Android native projects require presentation");
    Bridge bridge(android_activity);
    const auto session=android_activity.ui;
    bridge.configure(controls,presentation,frame_rate_overlay);
    using clock = std::chrono::steady_clock;
    constexpr auto step = std::chrono::nanoseconds(16666667);
    auto next = clock::now();
    std::array<TrackedPose,2> poses{};
    std::array<jint,2> reported{};
    we_match_frame_v1 last{};
    uint32_t generation = 0;
    bool announced = false, showing = false;
    bool reported_unsupported_preview_fx=false;
    while (true) {
        auto now = clock::now();
        if (now < next) {
            std::this_thread::sleep_until(next);
            now = clock::now();
        }
        if (now > next + step * 3) next = now;
        next += step;
        const auto sample = bridge.input();
        if (sample & (1ull << 63u)) break;
        if (sample & (1ull << 62u)) continue;

        const auto bits = [&](unsigned offset, uint64_t mask) { return (sample >> offset) & mask; };
        const auto axis = [&](unsigned offset) {
            const int v = int(bits(offset,255));
            return std::clamp(v < 128 ? v : v - 256,-127,127);
        };
        const we_match_input_v1 input{axis(0),axis(8),uint32_t(bits(16,511)),
            uint32_t(bits(25,511)),uint32_t(bits(34,511))};
        const auto ui = bits(43,127), row = bits(50,15);
        script::RunnerInput nav{bool(ui&1),bool(ui&2),bool(ui&4),bool(ui&8),bool(ui&16),bool(ui&32),bool(ui&64)};
        nav.touch_preview=true;
        if (row) nav.menu_item=uint32_t(row);
        {
            const std::lock_guard lock(session->mutex);
            session->controller.apply_next(nav);
        }
        tick(input,nav);

        const bool active = frame && visuals.active;
        if (!announced || visuals.generation != generation || showing != active) {
            bridge.set_scene(presentation,visuals);
            announced=true;
            showing=active;
            generation=visuals.generation;
            poses={};
            last={};
        }
        if (active) {
            if (last.round != frame->round) poses={};
            for (size_t i=0;i<poses.size();++i) {
                const bool hit = last.round == frame->round && frame->hp[i] < last.hp[i];
                const bool swing = i == 0 && (input.pressed & 7u);
                auto& p = poses[i];
                if (hit || swing) { p.kind = hit ? 3 : 2; p.timer = frame->tick + 12; }
                const bool moving = last.round == frame->round &&
                                    (frame->x[i] != last.x[i] || frame->z[i] != last.z[i]);
                reported[i] = frame->hp[i] == 0 ? 4 : frame->tick < p.timer ? p.kind : moving ? 1 : 0;
                if (hit && presentation->audio.contains("hit")) bridge.sound("hit",.72f);
            }
            last=*frame;
        }
        bridge.mix(host.audio_mix());
        for (const auto& sound : host.audio_cues()) bridge.sound(sound.cue_id,sound.volume);
        for (const auto& cue : host.anim_cues()) bridge.animation(cue);
        host.clear_audio_cues();
        host.clear_anim_cues();
        if ((!host.vfx_spawns().empty() || host.camera_cue().active) && !reported_unsupported_preview_fx) {
            reported_unsupported_preview_fx=true;
            __android_log_print(ANDROID_LOG_WARN,"WaterEngineProject",
                "RUNNER_ANDROID_PRESENTATION_UNSUPPORTED desktop_camera_and_script_vfx=1");
        }
        host.clear_vfx_spawns();
        host.clear_camera_cue();
        std::optional<ui::SurfaceSnapshot> ui_snapshot;
        {
            const std::lock_guard lock(session->mutex);
            if (session->controller.snapshot().frame!=host.ui_frame()) {
                session->controller.set_frame(host.ui_frame());
                session->dirty=true;
            }
            if (session->dirty) {
                ui_snapshot=session->controller.snapshot();
                session->dirty=false;
            }
        }
        std::optional<std::string> ui_packet;
        if (ui_snapshot) ui_packet=authored_ui_packet(*ui_snapshot);
        bridge.render(host,flow(),frame,active,reported,ui_packet);
    }
}

extern "C" JNIEXPORT jlong JNICALL
Java_org_waterengine_project_PlayerActivity_nativeCreateUi(JNIEnv*,jclass) {
    try {
        const std::lock_guard lock(sessions_mutex);
        if (next_session==0 || next_session==INT64_MAX) return 0;
        const auto id=next_session++;
        sessions.emplace(id,std::make_shared<UiSession>());
        return id;
    } catch (...) { return 0; }
}

extern "C" JNIEXPORT void JNICALL
Java_org_waterengine_project_PlayerActivity_nativeReleaseUi(JNIEnv*,jclass,jlong token) {
    try {
        const std::lock_guard lock(sessions_mutex);
        sessions.erase(token);
    } catch (...) {}
}

extern "C" JNIEXPORT void JNICALL
Java_org_waterengine_project_PlayerActivity_nativeUiMetrics(JNIEnv*,jclass,jlong token,jlong generation,
    jint width,jint height,jint left,jint top,jint right,jint bottom) {
    try {
        const auto state=ui_session(token);
        if (!state || generation<=0 || width<0 || height<0 || width>8192 || height>8192) return;
        const std::lock_guard lock(state->mutex);
        if (state->controller.set_metrics({uint64_t(generation),width,height,{left,top,right,bottom},true}))
            state->dirty=true;
    } catch (...) {}
}

extern "C" JNIEXPORT jint JNICALL
Java_org_waterengine_project_PlayerActivity_nativeUiPointer(JNIEnv*,jclass,jlong token,jlong generation,
    jlong revision,jint id,jint phase,jfloat x,jfloat y) {
    try {
        const auto state=ui_session(token);
        if (!state || generation<=0 || revision<0 || id<0 || phase<0 || phase>3) return jint(ui::PointerResult::stale);
        const std::lock_guard lock(state->mutex);
        const auto result=state->controller.pointer({{uint64_t(generation),uint64_t(revision)},uint32_t(id),
                                                  ui::PointerPhase(phase),{x,y}});
        if (result==ui::PointerResult::consumed) state->dirty=true;
        return jint(result);
    } catch (...) { return jint(ui::PointerResult::stale); }
}

extern "C" JNIEXPORT void JNICALL
Java_org_waterengine_project_PlayerActivity_nativeUiCancel(JNIEnv*,jclass,jlong token,jlong generation) {
    try {
        const auto state=ui_session(token);
        if (!state || generation<=0) return;
        const std::lock_guard lock(state->mutex);
        state->controller.cancel_all(uint64_t(generation));
        state->dirty=true;
    } catch (...) {}
}

extern "C" JNIEXPORT jboolean JNICALL
Java_org_waterengine_project_PlayerActivity_nativeUiKey(JNIEnv*,jclass,jlong token,jlong generation,jint code) {
    try {
        const auto state=ui_session(token);
        if (!state || generation<=0 || code<0 || code>6) return JNI_FALSE;
        const std::lock_guard lock(state->mutex);
        if (state->controller.snapshot().stamp.generation!=uint64_t(generation)) return JNI_FALSE;
        const auto handled=code==6 ? state->controller.confirm() : state->controller.move_focus(ui::Direction(code));
        if (handled) state->dirty=true;
        return handled ? JNI_TRUE : JNI_FALSE;
    } catch (...) { return JNI_FALSE; }
}

extern "C" JNIEXPORT jboolean JNICALL
Java_org_waterengine_project_PlayerActivity_nativeUiWheel(JNIEnv*,jclass,jlong token,jlong generation,jlong revision,
        jfloat x,jfloat y,jfloat dx,jfloat dy) {
    try {
        const auto state=ui_session(token);
        if (!state || generation<=0 || revision<0 || !std::isfinite(dx) || !std::isfinite(dy)) return JNI_FALSE;
        const std::lock_guard lock(state->mutex);
        const auto handled=state->controller.wheel({uint64_t(generation),uint64_t(revision)},{x,y},{dx,dy});
        if (handled) state->dirty=true;
        return handled ? JNI_TRUE : JNI_FALSE;
    } catch (...) { return JNI_FALSE; }
}

} // namespace waterengine::runner::android
