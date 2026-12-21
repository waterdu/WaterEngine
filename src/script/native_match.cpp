#include "native_match.hpp"
#include "waterengine/runner/melee_surface.hpp"
#include "waterengine/runner/projectile_surface.hpp"
#include "waterengine/runner/actor_motion.hpp"

#include <algorithm>
#include <filesystem>
#include <stdexcept>
#include <string>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__ANDROID__)
#include <dlfcn.h>
#endif

namespace waterengine::runner {
namespace {
void checked(int32_t code, const char* operation) {
    if (code != 0) throw std::runtime_error(std::string("native match ") + operation +
                                            " failed (" + std::to_string(code) + ")");
}
#if defined(_WIN32) || defined(__ANDROID__)
namespace fs = std::filesystem;
fs::path installed_module(std::string_view id) {
    if (id.empty() || id.size() > 64 || !std::all_of(id.begin(), id.end(), [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
    })) throw std::runtime_error("invalid native module id");

#ifdef _WIN32
    std::wstring path(32768, L'\0');
    const auto n = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (n == 0 || n >= path.size()) throw std::runtime_error("cannot locate WaterEngine executable");
    path.resize(n);
    std::error_code ec;
    const auto exe = fs::canonical(fs::path(path), ec);
    if (ec) throw std::runtime_error("cannot resolve WaterEngine executable");
    const auto folder = exe.parent_path() / L"plugins";
    const auto requested = folder / (std::string(id) + ".dll");
    for (const auto* p : {&folder, &requested}) {
        const DWORD attrs = GetFileAttributesW(p->c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES) {
            throw std::runtime_error("native match module is not installed: " + std::string(id));
        }
        if (attrs & FILE_ATTRIBUTE_REPARSE_POINT) {
            throw std::runtime_error("native module directory and file must not be redirects");
        }
    }
    const auto dll = fs::canonical(requested, ec);
    if (ec || dll.parent_path() != folder || !fs::is_regular_file(dll, ec)) {
        throw std::runtime_error("native module must be a regular file in the engine plugins directory");
    }
    return dll;
#else
    Dl_info info{};
    if (dladdr(reinterpret_cast<const void*>(&installed_module), &info) == 0 || !info.dli_fname)
        throw std::runtime_error("cannot locate installed Android host");
    std::error_code ec;
    const auto host = fs::canonical(fs::path(info.dli_fname), ec);
    if (ec) throw std::runtime_error("cannot resolve installed Android host");
    const auto requested = host.parent_path() / ("lib" + std::string(id) + ".so");
    const auto module = fs::canonical(requested, ec);
    if (ec || module.parent_path() != host.parent_path() || !fs::is_regular_file(module, ec))
        throw std::runtime_error("native match module is not installed in APK: " + std::string(id));
    return module;
#endif
}
#endif
} // namespace

NativeMatch::NativeMatch(std::string_view id, const we_match_setup_v1& setup, std::string_view recipe,
                         const we_match_launch_v1* launch,const we_match_direct_options_v1* direct,
                         const we_match_peer_relay_options_v1* relay) {
#ifdef _WIN32
    const auto dll = installed_module(id);
    auto handle = LoadLibraryExW(dll.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR |
                                 LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!handle) throw std::runtime_error("cannot load installed native module '" +
                                         std::string(id) + "' (Windows error " +
                                         std::to_string(GetLastError()) + ")");
    const auto symbol = [&](const char* label) { return GetProcAddress(handle, label); };
#elif defined(__ANDROID__)
    const auto file = installed_module(id);
    auto handle = dlopen(file.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!handle) throw std::runtime_error("cannot load installed Android module '" + std::string(id) + "'");
    const auto symbol = [&](const char* label) { return dlsym(handle, label); };
#endif
#if defined(_WIN32) || defined(__ANDROID__)
    library_ = handle;
    try {
        const auto query = reinterpret_cast<we_query_match_module_v1>(
            symbol("we_query_match_v1"));
        api_ = query ? query() : nullptr;
        if (!api_ || api_->abi_version != WE_MATCH_ABI_V1 || api_->api_size < sizeof(we_match_module_v1) ||
            !api_->create || !api_->destroy || !api_->read || !api_->step || !api_->restart) {
            throw std::runtime_error("installed native match module does not expose ABI v1");
        }
        if (direct || relay) {
            if (direct && relay) throw std::runtime_error("choose one direct provider");
            const auto create=direct?reinterpret_cast<we_match_create_direct_v1>(symbol("we_create_match_direct_v1")):nullptr;
            const auto create_relay=relay?reinterpret_cast<we_match_create_peer_relay_v1>(symbol("we_create_match_peer_relay_v1")):nullptr;
            direct_reader_=reinterpret_cast<we_match_read_direct_v1>(symbol("we_read_match_direct_v1"));
            direct_startup_reader_=reinterpret_cast<we_match_read_direct_startup_v1>(symbol("we_read_match_direct_startup_v1"));
            if (!launch || !(create || create_relay) || !direct_reader_)
                throw std::runtime_error(relay?"installed native module does not support authenticated peer relay" :
                                                "installed native module does not support loopback direct match");
            char reason[256]{};
            const auto bytes=recipe.empty()?nullptr:recipe.data(); const auto count=static_cast<uint32_t>(recipe.size());
            const auto status=create_relay?create_relay(&setup,launch,relay,bytes,count,&state_,reason,sizeof(reason)):
                                           create(&setup,launch,direct,bytes,count,&state_,reason,sizeof(reason));
            reason[sizeof(reason)-1]=0;
            if (status && reason[0]) throw std::runtime_error(reason);
            checked(status,"direct launch");
        } else if (launch) {
            const auto create = reinterpret_cast<we_match_create_configured_v1>(
                symbol("we_create_match_configured_v1"));
            if (!create) throw std::runtime_error("installed native module does not support configured launch");
            char reason[256]{};
            const auto status = create(&setup, launch, recipe.empty() ? nullptr : recipe.data(),
                                       static_cast<uint32_t>(recipe.size()), &state_, reason, sizeof(reason));
            reason[sizeof(reason) - 1] = 0;
            if (status && reason[0]) throw std::runtime_error(reason);
            checked(status, "configured launch");
        } else if (recipe.empty()) {
            checked(api_->create(&setup, &state_), "create");
        } else {
            const auto create = reinterpret_cast<we_match_create_with_recipe_v1>(
                symbol("we_create_match_with_recipe_v1"));
            if (!create) throw std::runtime_error("installed native module does not accept authored match recipes");
            char reason[256]{};
            const auto status = create(&setup, recipe.data(), static_cast<uint32_t>(recipe.size()),
                                       &state_, reason, sizeof(reason));
            reason[sizeof(reason)-1] = '\0';
            if (status && reason[0]) throw std::runtime_error(std::string("authored recipe: ") + reason);
            checked(status, "create with authored recipe");
        }
        if (!state_) throw std::runtime_error("native match create returned no session");
        visual_reader_ = reinterpret_cast<we_match_read_visual_v1>(symbol("we_read_match_visual_v1"));
        clock_reader_ = reinterpret_cast<we_match_read_clock_v1>(symbol("we_read_match_clock_v1"));
        presentation_reader_ = reinterpret_cast<we_match_read_presentation_v2>(symbol("we_read_match_presentation_v2"));
        combat_hud_reader_ = reinterpret_cast<we_match_read_combat_hud_v1>(symbol("we_read_match_combat_hud_v1"));
#ifdef WATERENGINE_RUNNER_DESKTOP
        motion_reader_ = reinterpret_cast<we_match_read_motion_v1>(symbol("we_read_match_motion_v1"));
        melee_reader_ = reinterpret_cast<we_match_read_melee_v1>(symbol("we_read_match_melee_v1"));
        projectile_reader_v2_ = reinterpret_cast<we_match_read_projectiles_v2>(symbol("we_read_match_projectiles_v2"));
        if (!projectile_reader_v2_)
            projectile_reader_ = reinterpret_cast<we_match_read_projectiles_v1>(symbol("we_read_match_projectiles_v1"));
#endif
        checked(api_->read(state_, &frame_), "read");
        if (const auto caps = reinterpret_cast<we_match_read_actions_v1>(symbol("we_read_match_actions_v1"))) {
            std::array<uint32_t,2> bits{};
            checked(caps(state_, bits.data()), "read available buttons");
            buttons_ = bits;
        }
    } catch (...) { close(); throw; }
#else
    (void)id;
    (void)setup;
    (void)recipe;
    (void)launch;
    (void)direct;
    throw std::runtime_error("native match modules are not available on this platform");
#endif
}

NativeMatch::~NativeMatch() { close(); }

void NativeMatch::close() noexcept {
    if (state_ && api_) api_->destroy(state_);
    state_ = nullptr;
    api_ = nullptr;
#ifdef _WIN32
    if (library_) FreeLibrary(static_cast<HMODULE>(library_));
#elif defined(__ANDROID__)
    if (library_) dlclose(library_);
#endif
    library_ = nullptr;
}

std::optional<we_match_presentation_v2> NativeMatch::presentation() const noexcept {
    if (!presentation_reader_ || !state_) return {};
    we_match_presentation_v2 out{};
    out.struct_size = sizeof(out);
    if (presentation_reader_(state_, &out) || out.struct_size != sizeof(out) ||
        out.event_count > WE_PRESENT_MAX_EVENTS || out.confirmed_tick > frame_.tick ||
        out.action_slot[0] > 65535 || out.action_slot[1] > 65535) return {};
    for (uint32_t i=0;i<out.event_count;++i) {
        const auto& e=out.events[i];
        if (!(e.id_hi || e.id_lo) || e.tick > out.confirmed_tick || e.kind < WE_PRESENT_EVENT_HIT || e.kind > WE_PRESENT_EVENT_MAX || e.source>2 || e.target>2 || e.action_slot>65535 ||
            (e.flags & ~(WE_PRESENT_EVENT_HAS_POSITION|WE_PRESENT_EVENT_CLASH_PROXY|WE_PRESENT_EVENT_EARLY_MELEE_COUNTER))) return {};
        if (e.kind==WE_PRESENT_EVENT_MELEE_CLASH) {
            const auto grade=e.reserved & 255u, other=(e.reserved>>8)&255u;
            if(!e.source || !e.target || e.source==e.target || !e.action_slot || !other ||
               grade<1 || grade>3 || e.reserved>>22 ||
               (e.flags&WE_PRESENT_EVENT_EARLY_MELEE_COUNTER) ||
               ((e.flags&WE_PRESENT_EVENT_CLASH_PROXY) && !(e.flags&WE_PRESENT_EVENT_HAS_POSITION))) return {};
        } else if((e.flags&WE_PRESENT_EVENT_CLASH_PROXY) ||
                  ((e.flags&WE_PRESENT_EVENT_EARLY_MELEE_COUNTER) && e.kind!=WE_PRESENT_EVENT_HIT)) return {};
    }
    return out;
}

std::optional<we_match_motion_v1> NativeMatch::motion() const noexcept {
    if (!motion_reader_ || !state_) return {};
    we_match_motion_v1 out{};
    out.struct_size=sizeof(out);
    if (motion_reader_(state_,&out) || !valid_motion_frame(out,frame_)) return {};
    return out;
}


std::optional<we_match_melee_v1> NativeMatch::melee() const noexcept {
    if (!melee_reader_ || !state_) return {};
    we_match_melee_v1 out{};
    out.struct_size=sizeof(out);
    if (melee_reader_(state_,&out) || !valid_melee_frame(out,frame_)) return {};
    return out;
}

std::optional<we_match_projectiles_v2> NativeMatch::projectiles() const noexcept {
    return read_projectile_frame(state_,frame_,projectile_reader_v2_,projectile_reader_);
}

std::optional<we_match_combat_hud_v1> NativeMatch::combat_hud() const noexcept {
    if (!combat_hud_reader_ || !state_) return {};
    we_match_combat_hud_v1 out{};
    out.struct_size = sizeof(out);
    if (combat_hud_reader_(state_, &out) || out.struct_size!=sizeof(out) ||
        out.tick!=frame_.tick || out.round!=frame_.round || out.local_seat>2u) return {};
    for (uint32_t seat=0;seat<2u;++seat) {
        const auto& v=out.received[seat];
        if (v.hit_tick>out.tick || v.rate_bp>10000u || v.limit_percent>1000u ||
            (v.flags & ~(WE_HUD_COUNTER|WE_HUD_LIMIT_BREAK))) return {};
        if (v.hits ? (v.source!=2u-seat || !v.hit_tick) :
            (v.damage||v.rate_bp||v.limit_percent||v.source||v.hit_tick||v.flags)) return {};
    }
    return out;
}

std::optional<we_match_clock_v1> NativeMatch::clock() const noexcept {
    if(!clock_reader_ || !state_) return {};
    we_match_clock_v1 out{};
    out.struct_size=sizeof(out);
    if(clock_reader_(state_,&out) || out.struct_size!=sizeof(out) ||
       out.tick!=frame_.tick || out.round!=frame_.round || out.reserved ||
       out.combat_tick>out.tick || out.freeze_remaining>600u) return {};
    return out;
}

std::optional<we_match_visual_v1> NativeMatch::visual() const noexcept {
    if (!visual_reader_ || !state_) return {};
    we_match_visual_v1 out{};
    out.struct_size = sizeof(out);
    if (visual_reader_(state_, &out) || out.struct_size != sizeof(out) ||
        out.projectile_count > WE_VISUAL_MAX_PROJECTILES ||
        out.pose[0] >= WE_POSE_COUNT || out.pose[1] >= WE_POSE_COUNT) return {};
    return out;
}

std::optional<we_match_direct_status_v1> NativeMatch::direct() const noexcept {
    if (!direct_reader_ || !state_) return {};
    we_match_direct_status_v1 s{};
    s.struct_size=sizeof(s);
    if (direct_reader_(state_,&s) || s.struct_size!=sizeof(s) || s.reserved ||
        s.phase<WE_DIRECT_WAITING || s.phase>WE_DIRECT_FAILED || s.local_seat<1 || s.local_seat>2 ||
        s.confirmed_tick!=frame_.tick || s.error>WE_DIRECT_RELAY_UNAVAILABLE) return {};
    return s;
}

std::optional<we_match_direct_startup_v1> NativeMatch::direct_startup() const noexcept {
    if (!direct_startup_reader_ || !state_ || frame_.phase!=WE_MATCH_FIGHTING) return {};
    we_match_direct_startup_v1 s{};
    s.struct_size=sizeof(s);
    if (direct_startup_reader_(state_,&s) || s.struct_size!=sizeof(s) || s.local_seat<1 || s.local_seat>2 ||
        s.round!=frame_.round || s.input_tick<frame_.tick || s.input_tick-frame_.tick>120 || s.sample_tick>2 ||
        (s.pose!=WE_POSE_ATTACK && s.pose!=WE_POSE_CAST) || !s.skill_slot || s.skill_slot>255 || s.elapsed_us>=450000) return {};
    return s;
}

void NativeMatch::step(const we_match_input_v1& p1, const we_match_input_v1* p2) {
    checked(api_->step(state_, &p1, p2, &frame_), "step");
}

void NativeMatch::restart() {
    checked(api_->restart(state_, &frame_), "restart");
}
} // namespace waterengine::runner
