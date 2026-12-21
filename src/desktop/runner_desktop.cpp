#include "runner_desktop.hpp"
#include "desktop_double_tap.hpp"
#include "confirmed_slow_motion.hpp"
#include "stage_declaration_dim.hpp"
#include "runner_framing.hpp"
#include "hud_overlay.hpp"
#include "frame_rate.hpp"
#include "desktop_render_budget.hpp"
#include <cwchar>
#include "filament_kit.hpp"
#include "plate_pipeline.hpp"
#include "filament_world_cards.hpp"
#include "filament_cloud_sea.hpp"
#include "filament_style_front.hpp"
#include "pbr_optics.hpp"
#include "scene_batch.hpp"
#include "world_read.hpp"
#include "glb_limits.hpp"
#include "vfx_light_rig.hpp"
#include "vfx_depth_pass.hpp"
#include "volume_screen_pass.hpp"
#include "filament_vfx.hpp"
#include "filament_gpu_debris.hpp"
#include "filament_flow_ribbons.hpp"
#include "character_stage_render.hpp"
#include "filament_footstep_fx.hpp"
#include "filament_text_cards.hpp"
#include "filament_water.hpp"
#include "water_color_capture.hpp"
#include "filament_environment.hpp"
#include "filament_scene_lights.hpp"
#include "filament_melee_clash.hpp"
#include "filament_camera_occlusion.hpp"
#include "filament_weather_backdrop.hpp"
#include "filament_spring_bone.hpp"
#include <gltfio/materials/uberarchive.h>
#include <utils/NameComponentManager.h>
#include "runner_audio.hpp"
#include "postcard_compose.hpp"
#include "waterengine/input_frame.hpp"
#include "waterengine/runner/event_gate.hpp"
#include "waterengine/runner/melee_surface.hpp"
#include "waterengine/runner/projectile_atlas.hpp"
#include "waterengine/runner/effect_position.hpp"
#include "waterengine/runner/cinema_look.hpp"
#include "waterengine/runner/physical_bindings.hpp"
#include "waterengine/lua_host.hpp"
#include "waterengine/ui/frame_layout.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <filament/Camera.h>
#include <filament/Frustum.h>
#include <unordered_map>
#include <filament/ColorGrading.h>
#include <filament/ToneMapper.h>
#include <filament/Engine.h>
#include <filament/TransformManager.h>
#include <filament/Renderer.h>
#include <filament/SwapChain.h>
#include <filament/View.h>
#include <filament/Viewport.h>
#include <utils/EntityManager.h>
#include <math/mat4.h>
#include <math/quat.h>
#include <array>
#include <cmath>
#include <deque>
#include <fstream>
#include <future>
#include <chrono>
#include <iomanip>
#include <sstream>
#include <set>
#include <vector>
#include <iostream>
#include <gltfio/Animator.h>
#include <gltfio/AssetLoader.h>
#include <gltfio/FilamentAsset.h>
#include <gltfio/FilamentInstance.h>
#include <gltfio/ResourceLoader.h>
#include <gltfio/TextureProvider.h>

#include <algorithm>
#include <memory>
#include <utility>
#include <stdexcept>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#include "runner_icon_resource.h"
#endif

namespace desktop {
namespace {
using namespace filament;

struct Video {
    Video() { SDL_SetMainReady(); }
    ~Video() { SDL_Quit(); }
};

struct RenderHost {
    Engine* engine = nullptr;
    SwapChain* swap = nullptr;
    Renderer* renderer = nullptr;
    Scene* scene = nullptr;
    View* view = nullptr;
    utils::Entity camera;
    Camera* camera_view = nullptr;
    HudOverlay hud;
    HudOverlay performance_badge;
    Material* arena_material = nullptr;
    std::array<MaterialInstance*, 3> arena_instances{};
    std::array<MeshEntity, 3> meshes{};

    ~RenderHost() {
        if (!engine) return;
        performance_badge.shutdown(*engine);
        hud.shutdown(*engine);
        if (arena_material) {
            for (auto& mesh : meshes) destroyMesh(*engine, *scene, mesh);
            for (auto* instance : arena_instances) if (instance) engine->destroy(instance);
            engine->destroy(arena_material);
        }
        if (view) engine->destroy(view);
        if (scene) engine->destroy(scene);
        if (camera) {
            engine->destroyCameraComponent(camera);
            utils::EntityManager::get().destroy(camera);
        }
        if (renderer) engine->destroy(renderer);
        if (swap) engine->destroy(swap);
        engine->flushAndWait();
        Engine::destroy(&engine);
    }
};

bool init_arena(RenderHost& host, const std::string& base) {
    auto& engine = *host.engine;
    host.arena_material = loadMaterialFile(engine, base + "arena_floor.filamat");
    if (!host.arena_material) return false;
    using filament::math::float3;
    constexpr std::array<float3, 3> colors{{{0.085f, 0.13f, 0.20f},
                                            {0.04f, 0.67f, 0.99f},
                                            {0.98f, 0.16f, 0.30f}}};
    for (unsigned i = 0; i < host.meshes.size(); ++i) {
        auto* mi = host.arena_material->createInstance();
        if (!mi) return false;
        host.arena_instances[i] = mi;
        mi->setParameter("baseColor", colors[i]);
        mi->setParameter("tileColor", colors[i] * .5f);
        mi->setParameter("glowColor", i ? colors[i] * .5f : float3{.04f, .12f, .22f});
        host.meshes[i] = i == 0 ? buildFloorMesh(engine, *host.scene, mi, 1.0f)
                                 : buildGroundRing(engine, *host.scene, mi, 0.4f, 1.35f);
    }
    return true;
}

void update_arena(RenderHost& host, const we_match_frame_v1& frame, int w, int h) {
    using filament::math::float3;
    using filament::math::mat4f;
    constexpr float unit = 6000.0f;
    const float cx = (float(frame.min_x) + float(frame.max_x)) * .5f / unit;
    const float cz = (float(frame.min_z) + float(frame.max_z)) * .5f / unit;
    const float hx = (float(frame.max_x) - float(frame.min_x)) * .5f / unit;
    const float hz = (float(frame.max_z) - float(frame.min_z)) * .5f / unit;
    const float aspect = float(w) / float(h);
    const float halfH = std::max({hz * 1.22f, hx * 1.10f / aspect, 1.0f});
    const float halfW = halfH * aspect;
    host.camera_view->lookAt({cx, 50, cz}, {cx, 0, cz}, {0, 0, -1});
    host.camera_view->setProjection(Camera::Projection::ORTHO, -halfW, halfW, -halfH, halfH, .1f, 100.0f);
    auto& transforms = host.engine->getTransformManager();
    const auto set = [&](unsigned i, const mat4f& transform) {
        const auto entity = host.meshes[i].entity;
        if (!transforms.hasComponent(entity)) transforms.create(entity);
        transforms.setTransform(transforms.getInstance(entity), transform);
    };
    set(0, mat4f::translation(float3{cx, 0, cz}) * mat4f::scaling(float3{hx, 1, hz}));
    for (unsigned i = 0; i < 2; ++i) {
        set(i + 1, mat4f::translation(float3{frame.x[i] / unit, .08f, frame.z[i] / unit}));
    }
}

// Presentation is read-only with respect to simulation.
class ProjectVisuals {
    using ModelDefinition = waterengine::runner::ModelDefinition;
    using Presentation = waterengine::runner::Presentation;
    using VisualSelection = waterengine::runner::VisualSelection;
    using Playback = waterengine::runner::AnimationPlayback;
    using Effect = waterengine::runner::EffectDefinition;
    struct ScriptEffect { waterengine::vfx::Vec3 position; const Effect* kind{}; uint64_t started{}; float yaw{}, scale=1.f, drift_m{}; };
    struct PreviewEffects {
        size_t requested{}, accepted{}, invalid{}, missing{}, overflow{}, paused{}, active{};
        FilamentVfxStats draw{};
    };
    struct DirectorCue { waterengine::script::CameraCueCommand data; uint64_t started{}; };
    struct Model {
        bool optical_coverage=false;
        struct EmissivePulse {
            MaterialInstance* target{};
            filament::math::float3 base{};
            int depth{}, period{};
        };
        std::vector<EmissivePulse> emissive_pulses;
        std::optional<uint64_t> last_pulse_tick;
        gltfio::FilamentAsset* asset = nullptr;
        gltfio::AssetLoader* asset_owner = nullptr;
        gltfio::Animator* animator = nullptr;
        std::array<int, WE_POSE_COUNT> clips{};
        int dodge_right_clip = -1;
        uint32_t pose = WE_POSE_IDLE, action_serial = 0;
        float confirmed_anim_time=0, confirmed_fade_time=0, confirmed_fade_alpha=-1;
        int clip = -1, previous_clip = -1;
        uint64_t start = 0, previous_start = 0, cue_until = 0;
        Playback playback{}, previous_playback{};
        std::array<Playback, WE_POSE_COUNT> rules{};
        std::map<uint32_t,int> skill_clips;
        std::array<int, WE_MOTION_COUNT> motion_clips{};
        uint32_t motion_kind=WE_MOTION_UNKNOWN, motion_serial=0;
        float elevation=0;
        std::optional<float> authoritative_age, previous_authoritative_age, authoritative_blend_start;
        int fade_ms = 0;
        float scale = 1, yaw = 0, model_yaw = 0, offset_y = 0, height = 1.5f, width = 1.5f, depth = 1.0f;
        double radius_override = 0;
        filament::Aabb bounds{};
        uint32_t fx_hit = 0, fx_slash = 0;
        bool contact_active = false;
        uint32_t attack_until = 0, hit_until = 0;
        int cue = -1;
        bool handover_restorable = false;
        desktop::FilamentSpringBoneAdapter spring;
    };
    using Character = waterengine::runner::CharacterVisual;
    using Attachment = waterengine::runner::AttachmentDefinition;
    struct PreviewVersion {
        std::filesystem::path body, weapon;
        uintmax_t body_size{}, weapon_size{};
        std::filesystem::file_time_type body_mtime{}, weapon_mtime{};
        bool operator==(const PreviewVersion&) const = default;
    };
    struct PreviewFileIdentity {
        uint64_t volume{};
        std::array<uint8_t,16> id{};
        int64_t changed{}, written{}, size{};
        bool operator==(const PreviewFileIdentity&) const = default;
    };
    // Size and modification time alone allow stale poses after an atomic re-export.
    // Require a local filesystem that exposes both durable identity and change time.
    static std::optional<PreviewFileIdentity> preview_file_identity(const std::filesystem::path& path) {
#ifdef _WIN32
        auto h=CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                          nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if (h==INVALID_HANDLE_VALUE) return {};
        FILE_ID_INFO id{};
        FILE_BASIC_INFO times{};
        FILE_STANDARD_INFO size{};
        wchar_t volume_type[16]{};
        const bool strong=GetFileType(h)==FILE_TYPE_DISK &&
            GetVolumeInformationByHandleW(h,nullptr,0,nullptr,nullptr,nullptr,volume_type,16) &&
            (std::wstring_view(volume_type)==L"NTFS" || std::wstring_view(volume_type)==L"ReFS") &&
            GetFileInformationByHandleEx(h,FileIdInfo,&id,sizeof(id)) &&
            GetFileInformationByHandleEx(h,FileBasicInfo,&times,sizeof(times)) &&
            GetFileInformationByHandleEx(h,FileStandardInfo,&size,sizeof(size)) &&
            !(times.FileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)) &&
            times.ChangeTime.QuadPart>0 && size.EndOfFile.QuadPart>0;
        CloseHandle(h);
        if (strong) {
            PreviewFileIdentity identity{id.VolumeSerialNumber,{},times.ChangeTime.QuadPart,
                                         times.LastWriteTime.QuadPart,size.EndOfFile.QuadPart};
            std::copy_n(id.FileId.Identifier,identity.id.size(),identity.id.begin());
            return identity;
        }
#else
        (void)path;
#endif
        return {};
    }
    struct PreviewActor {
        uint32_t id{};
        PreviewVersion version;
        Model body, weapon;
    };
    struct PreviewRead { std::vector<uint8_t> body, weapon; bool body_restorable=false; };
    struct HeldPreview {
        Model body;
        uint32_t id{};
        PreviewFileIdentity identity;
        uint64_t until_step{};
    };
    struct PreviewShot {
        filament::math::double3 eye, focus;
        double fov{};
    };
    struct PreviewJob {
        PreviewActor fresh;
        std::future<PreviewRead> read;
        std::vector<uint8_t> weapon_bytes;
        bool uploading_weapon = false;
        std::optional<PreviewFileIdentity> source_identity;
        uint64_t start{};
        std::unique_ptr<gltfio::TextureProvider> textures;
        std::unique_ptr<gltfio::ResourceLoader> resources; // destroyed before texture provider
    };
public:
    ProjectVisuals(Engine& engine, Scene& scene, View& view, const Presentation& manifest, bool legacy,
                   waterengine::runner::RenderProfile profile = waterengine::runner::RenderProfile::legacy)
        : engine_(engine),scene_(scene),view_(view),legacy_view_(legacy),profile_(profile),manifest_(manifest),environment_fx_(engine,scene,view),weather_backdrop_(engine,scene),celestial_backdrop_(engine,scene),footstep_draw_(engine,scene),gpu_debris_(engine,scene),scene_lights_(engine,scene) {}
    void update_reflection_probe(const Camera& camera) {
        if (scene_lights_.has_reflection_probes() && scene_lights_.choose_reflection_probe(camera.getPosition(),verify_visuals_))
            view_.clearFrameHistory(engine_); // do not mix history from distinct cubemaps
        if (pbr_provider_ && level_.asset && level_.asset->getInstance()) {
            const auto state=scene_lights_.box_state();
            const auto count=pbr_provider_->configure_box_probes(*level_.asset->getInstance(),state);
            if (verify_visuals_ && state.enabled && count && !reported_box_coats_) {
                reported_box_coats_=true;
                std::cout << "RUNNER_BOX_PROBE_COAT materials=" << count << " mode=per_surface_ray_box\n";
            }
        }
    }
    bool world_gpu_budget_enabled() const noexcept { return world_render_.adaptive.has_value(); }
    // Called only before rendering the 3D view. UI and simulation are untouched.
    void update_world_gpu_budget(const Renderer& renderer, unsigned frame, int w, int h) {
        if (!world_render_.adaptive) return;
        const bool resized=w!=world_width_ || h!=world_height_;
        if (!resized && (frame&3u)!=0) return;
        auto past=renderer.getFrameInfoHistory(16);
        std::sort(past.begin(),past.end(),[](const auto& a,const auto& b){return a.frameId<b.frameId;});
        const auto newest=past.empty() ? 0u : past.back().frameId;
        const auto& cfg=*world_render_.adaptive;
        if (resized) {
            world_width_=w;world_height_=h;
            const bool changed_ssr=world_budget_.reflection_tier()!=0;
            world_budget_.reset(cfg.min_scale_percent,cfg.max_scale_percent,cfg.budget_us,newest,
                                world_ssr_base_.enabled && view_.isPostProcessingEnabled());
            if (changed_ssr) {
                apply_world_ssr(0);
                view_.clearFrameHistory(engine_);
            }
            start_world_gpu_epoch();
            set_world_scale(world_budget_.scale(),world_render_.upscaler);
            std::cout << "RUNNER_WORLD_ADAPTIVE event=reset frame=" << frame
                << " scale_percent=" << world_budget_.scale() << " budget_us=" << cfg.budget_us
                << " output=" << w << 'x' << h << '\n';
            return;
        }
        for (const auto& f:past) {
            if (f.beginFrame<world_gpu_epoch_ns_) continue;
            if (const auto next=world_budget_.observe(f.frameId,f.gpuFrameDuration)) {
                world_budget_.restart_window(newest);
                start_world_gpu_epoch();
                if (next->reflection_changed) {
                    const auto optics=apply_world_ssr(next->reflection_tier);
                    view_.clearFrameHistory(engine_);
                    std::cout << "RUNNER_SSR_TIER event=" << (next->down?"lower":"raise")
                        << " frame=" << frame << " tier=" << next->reflection_tier
                        << " distance_cm=" << optics.distance_cm << " stride_px=" << optics.stride_px
                        << " scale_percent=" << world_scale_percent_ << " gpu_us=" << next->gpu_us
                        << " budget_us=" << cfg.budget_us << '\n';
                    break;
                }
                set_world_scale(next->scale,world_render_.upscaler);
                std::cout << "RUNNER_WORLD_ADAPTIVE event=" << (next->down?"lower":"raise")
                    << " frame=" << frame << " scale_percent=" << next->scale
                    << (next->down?" gpu_p75_us=":" gpu_p80_us=") << next->gpu_us << " budget_us=" << cfg.budget_us << '\n';
                break;
            }
        }
    }
    ProjectVisuals(const ProjectVisuals&) = delete;
    ProjectVisuals& operator=(const ProjectVisuals&) = delete;
    ~ProjectVisuals() {
        release();
        set_environment(nullptr);
        effects_.shutdown();
        text_cards_.shutdown();
        water_.shutdown();
        for (auto* texture:projectile_textures_) if (texture) engine_.destroy(texture);
        for (auto* texture:effect_textures_) if (texture) engine_.destroy(texture);
        if (loader_) gltfio::AssetLoader::destroy(&loader_);
        if (pbr_loader_) gltfio::AssetLoader::destroy(&pbr_loader_);
        if (pbr_provider_) pbr_provider_->destroyMaterials();
        provider_.reset();
        if (opaque_) engine_.destroy(opaque_);
        if (alpha_) engine_.destroy(alpha_);
        if (mask_) engine_.destroy(mask_);
        if (scene_instanced_lod_) engine_.destroy(scene_instanced_lod_);
        if (scene_instanced_) engine_.destroy(scene_instanced_);
        if (white_) engine_.destroy(white_);
    }

    void initialize(const std::string& base, bool silent) {
        verify_visuals_ = silent;
        footstep_draw_.set_path(base);
        opaque_ = loadMaterialFile(engine_, base + "toon.filamat");
        alpha_ = loadMaterialFile(engine_, base + "toon_alpha.filamat");
        mask_ = loadMaterialFile(engine_, base + "toon_mask.filamat");
        scene_instanced_ = loadMaterialFile(engine_, base + "scene_instanced.filamat");
        std::error_code lod_file_ec;
        const auto lod_path=base + "scene_instanced_lod.filamat";
        if(scene_instanced_&&std::filesystem::is_regular_file(std::filesystem::path(lod_path),lod_file_ec))
            scene_instanced_lod_ = loadMaterialFile(engine_,lod_path);
        white_ = createWhiteTexture(engine_);
        if (!text_cards_.init(engine_, scene_, base + "text_card.filamat"))
            std::cerr << "RUNNER_TEXT_CARDS_FALLBACK reason=missing_text_card_material\n";
        water_material_path_=base + "water.filamat";
        if (!water_.init(water_material_path_))
            std::cerr << "RUNNER_WATER_FALLBACK reason=missing_water_material\n";
        if(!flow_ribbons_.init(engine_,scene_,base+"flow_ribbon.filamat",base+"flow_volume.filamat",manifest_.flow_ribbons))
            fail("could not initialize world flow ribbons");
        if (!screen_vfx_.init(base + "vfx_screen.filamat"))
            std::cerr << "RUNNER_VOLUME_SCREEN_FALLBACK reason=missing_vfx_screen_material\n";
        if (!opaque_ || !alpha_ || !white_) fail("could not initialize project GLB materials");
        using filament::math::float3;
        provider_ = std::make_unique<ToonMaterialProvider>(engine_, opaque_, alpha_, white_,
            normalize(float3{.48f, .72f, .55f}), float3{.66f, .60f, .74f});
        provider_->set_mask_material(mask_);
        loader_ = gltfio::AssetLoader::create({&engine_, provider_.get(), &names_});
        if (!loader_) fail("could not initialize project GLB loader");
        if(manifest_.melee_clash_feedback && !manifest_.melee_clash_feedback->reduced_flash)
            melee_clash_.initialize_light();
        const bool ambient_particles = std::any_of(manifest_.levels.begin(),manifest_.levels.end(),
            [](const auto& v){ return v.second.environment && v.second.environment->effects &&
                v.second.environment->effects->ambient_particles.enabled; });
        const bool temporal_weather=std::any_of(manifest_.levels.begin(),manifest_.levels.end(),
            [](const auto& row){return row.second.environment && row.second.environment->day_cycle;});
        if(temporal_weather && !weather_backdrop_.init(base+"weather_backdrop.filamat"))
            std::cerr<<"RUNNER_DAY_CYCLE_FALLBACK reason=weather_backdrop_unavailable\n";
        const bool style_demo=std::any_of(manifest_.levels.begin(),manifest_.levels.end(),
            [](const auto& row){return row.second.style_front && row.second.style_front->enabled;});
        if(style_demo&&!style_backdrop_.init(base+"weather_backdrop.filamat"))
            std::cerr<<"RUNNER_STYLE_SKY_FALLBACK reason=missing_backdrop_material\n";
        const bool celestial=std::any_of(manifest_.levels.begin(),manifest_.levels.end(),
            [](const auto& row){return row.second.environment && row.second.environment->panorama_cycle;});
        if(celestial && !(celestial_backdrop_ready_=celestial_backdrop_.init(base+"celestial_backdrop.filamat")))
            std::cerr<<"RUNNER_PANORAMA_FALLBACK reason=celestial_material_unavailable\n";
        if (!manifest_.effects.empty() || manifest_.seat_marker_rgb || !manifest_.projectile_atlases.empty() ||
            temporal_weather ||
            manifest_.melee_clash_feedback || ambient_particles ||
            std::any_of(manifest_.characters.begin(), manifest_.characters.end(),
                [](const auto& item) { return item.second.effect_rgb != 0; })) {
            FilamentVfxPoolConfig cfg{};
            cfg.billboard_capacity = 24 + (manifest_.projectile_atlases.empty()?0:WE_PROJECTILE_MAX_V2);
            if(manifest_.melee_clash_feedback) cfg.billboard_capacity+=FilamentMeleeClash::max_billboards;
            if(std::any_of(manifest_.levels.begin(),manifest_.levels.end(),
                [](const auto& v){return v.second.environment && bool(v.second.environment->weather);}))cfg.billboard_capacity+=12;
            if(std::any_of(manifest_.effects.begin(),manifest_.effects.end(),
                [](const auto& v){return v.second.shape==Effect::Shape::impact_burst;}))cfg.billboard_capacity+=16;
            if(std::any_of(manifest_.effects.begin(),manifest_.effects.end(),
                [](const auto& v){return v.second.shape==Effect::Shape::spark_spray ||
                                             v.second.shape==Effect::Shape::fragment_spray;}))
                cfg.billboard_capacity+=spark_sprays_per_frame*(spark_streaks+1);
            cfg.trail_capacity = 8; cfg.beam_capacity = 4;
            size_t ground_petals=0;
            for(const auto& v:manifest_.levels){
                if(!v.second.environment||!v.second.environment->effects)continue;
                const auto& ap=v.second.environment->effects->ambient_particles;
                if(ap.enabled)ground_petals=std::max(ground_petals,ap.regions.size()*
                      waterengine::vfx::ambient_slots_per_region(ap.quality));
            }
            cfg.quad_capacity = 4+ground_petals; cfg.ring_capacity = 12; cfg.crescent_capacity = 10;
            cfg.octahedron_capacity = 16; cfg.disc_capacity = 6;
            if (std::any_of(manifest_.characters.begin(),manifest_.characters.end(),
                           [](const auto& entry){return entry.second.action_effects_authority;}))
                cfg.prism_capacity=2;
            if (std::any_of(manifest_.effects.begin(),manifest_.effects.end(),
                           [](const auto& entry){return entry.second.shape==Effect::Shape::slash_triple;}))
                cfg.slash_triple_capacity=8;
            if (std::any_of(manifest_.effects.begin(),manifest_.effects.end(),
                [](const auto& v){return v.second.shape==Effect::Shape::sprite;}))cfg.billboard_capacity+=24;
            if(temporal_weather)cfg.billboard_capacity+=100;
            cfg.billboard_capacity += 64 + 96; cfg.ring_capacity += 10; cfg.disc_capacity += 1;
            if (!effects_.init(engine_, scene_, base + "vfx_unlit.filamat", white_, cfg))
                fail("could not initialize project effects");
            for (const auto& [path,id]:manifest_.projectile_atlases) {
                auto* texture=make_projectile_atlas(path);
                if (!texture) fail("could not decode bounded projectile atlas: "+path_utf8(path));
                projectile_textures_.at(id-1)=texture;
                if (!effects_.set_texture_slot(id,texture)) fail("could not reserve projectile atlas texture");
            }
            // W4: sprite-effect textures share the 15-slot atlas table, allocated
            // from the top down so existing low-numbered projectile atlases stay put.
            uint32_t next_slot = waterengine::runner::projectile_atlas_max_slots;
            for (const auto& [id,effect]:manifest_.effects) {
                if (effect.shape != Effect::Shape::sprite || effect.texture.empty()) continue;
                while (next_slot > 0) {
                    bool used = false;
                    for (const auto& [_,pid]:manifest_.projectile_atlases) if (pid == next_slot) used = true;
                    for (const auto& [_,slot]:effect_texture_slots_) if (slot == next_slot) used = true;
                    if (!used) break;
                    --next_slot;
                }
                if (next_slot == 0) fail("no free texture slot for sprite effect "+id);
                auto* texture=make_sprite_texture(effect.texture, effect.frames);
                if (!texture) fail("could not decode sprite effect texture: "+path_utf8(effect.texture));
                if (!effects_.set_texture_slot(uint16_t(next_slot),texture))
                    fail("could not reserve sprite effect texture slot");
                effect_textures_.push_back(texture);
                effect_texture_slots_[&effect]=uint16_t(next_slot);
                --next_slot;
            }
        }
        // Effects authored after initialize (e.g. preview-only) keep deterministic order.
    }

    void tick(const VisualSelection& selection, const we_match_frame_v1& frame,
              const we_match_input_v1& input, waterengine::script::LuaHost& lua, RunnerAudio& sound) {
        direct_seat_=selection.direct_seat;
        if (!level_.asset || preview_mode_ || level_id_ != selection.level || roster_ != selection.roster) {
            const auto& level = manifest_.levels.at(selection.level);
            auto load_started=profile_preview_?SDL_GetTicksNS():0;
            Model reusable;
            auto seat=actors_.size();
            // Take at most one restorable preview; a matching menu handoff
            // avoids decoding the actor again after choosing immediate Practice.
            const auto kept=preview_mode_ && !direct_seat_ && held_preview_ &&
                presentation_step_<=held_preview_->until_step;
            for (size_t i=0;i<actors_.size();++i) {
                const auto id=selection.roster[i];
                const auto& def=manifest_.characters.at(id);
                if (!def.material_overrides.empty()) continue;
                if (preview_mode_ && handover_version_ && actors_[0].asset && id==preview_id_ &&
                    preview_file_identity(def.model)==handover_version_) {
                    reusable=detach_ready_preview();
                } else if (kept && id==held_preview_->id &&
                    preview_file_identity(def.model)==std::optional{held_preview_->identity}) {
                    reusable=std::exchange(held_preview_->body,Model{});
                } else continue;
                seat=i;
                break;
            }
            try {
                release();
                set_environment(level.environment ? &*level.environment : nullptr);
                profiling_model_=profile_preview_;
                load_level_model(level);
                transform(level_, {0, 0, 0});
                for (size_t i = 0; i < actors_.size(); ++i) {
                    const auto& def = manifest_.characters.at(selection.roster[i]);
                    if (i==seat) {
                        actors_[i]=std::exchange(reusable,Model{});
                        auto* asset=actors_[i].asset;
                        scene_.addEntities(asset->getEntities(),asset->getEntityCount());
                        if (profile_preview_) std::cout<<"RUNNER_BATTLE_REUSE fighter="
                            <<selection.roster[i]<<" seat="<<i+1<<'\n';
                    } else load_character(actors_[i],def,uint32_t(i+1));
                    scene_lights_.shadow_flags(*actors_[i].asset,true,false);
                    stage_attachment(i,def,uint32_t(i+1));
                }
                if (profile_preview_) std::cout<<"RUNNER_BATTLE_PREPARE cpu_us="
                    <<(SDL_GetTicksNS()-load_started)/1000<<'\n';
            } catch (...) {
                remove_model(reusable,false);
                profiling_model_=false;
                throw;
            }
            profiling_model_=false;
            inspection_view(false);
            preview_mode_ = false;
            camera_seeded_ = false;
            last_ = {};
            level_id_ = selection.level;
            roster_ = selection.roster;
            std::cout << "RUNNER_VISUAL_LEVEL id=" << level_id_ << " actors=2"
                      << " animation_slots=" << waterengine::runner::animation_keys.size() << " bgm=" << (level.bgm.empty() ? "none" : level.bgm) << '\n';
        }
        const bool reset = frame.round != last_.round || frame.tick < last_.tick || generation_ != selection.generation;
        if (generation_ != selection.generation) confirmed_provider_=false;
        if (selection.confirmed) confirmed_provider_=true;
        if (reset) {
            ending_visual_ticks_ = 0;
            camera_occlusion_.restore();
            camera_seeded_ = false;
            director_.reset();
            seat_follow_.reset();
            script_effects_ = {};
            melee_clash_.clear();
            generation_ = selection.generation;
            slow_motion_ = {};
            for (auto& a : actors_) {
                a.attack_until = a.hit_until = a.cue_until = 0;
                a.cue = a.clip = a.previous_clip = -1;
                a.fx_hit = a.fx_slash = 0; a.contact_active = false;
                a.motion_kind=WE_MOTION_UNKNOWN; a.motion_serial=0; a.elevation=0;
                a.authoritative_age.reset(); a.previous_authoritative_age.reset();
                a.authoritative_blend_start.reset();
            }
        }
        // The authoritative tick freezes after a result; only the presentation clock advances.
        if (frame.phase != WE_MATCH_FIGHTING && frame.tick == last_.tick && !reset)
            ending_visual_ticks_ = std::min(ending_visual_ticks_ + 1, 600u);
        else ending_visual_ticks_ = 0;
        const auto before_frozen=world_frozen_;
        const auto clock=selection.clock ? std::optional{uint64_t(selection.clock->combat_tick)} : std::nullopt;
        world_frozen_=clock && (selection.clock->freeze_remaining ||
                               (!reset && before_frozen && combat_tick_==clock));
        combat_tick_=clock;
        if (clock && world_frozen_ && selection.confirmed && !selection.paused) {
            const auto& s=*selection.confirmed;
            for (size_t i=0;i<s.event_count;++i) {
                const auto& e=s.events[i];
                if (slow_motion_.start(*selection.clock,e)) {
                    slow_actors_={};
                    if (verify_visuals_) std::cout<<"RUNNER_SLOW_MOTION_BEGIN round="<<frame.round<<" tick="<<frame.tick
                        <<" event="<<e.id_hi<<':'<<e.id_lo<<" dodger="<<e.source
                        <<" remaining="<<selection.clock->freeze_remaining<<'\n';
                }
            }
        }
        slow_sample_=(clock && !selection.paused)?slow_motion_.sample(*selection.clock):desktop::SlowMotionSample{};
        const auto visual_tick = combat_tick_.value_or(frame.tick) + ending_visual_ticks_;
        const uint32_t feedback_tick = uint32_t(combat_tick_.value_or(frame.tick));
        for (const auto& cue : lua.anim_cues()) {
            if (cue.actor_id < 1 || cue.actor_id > 2) fail("play_anim: actor ID must be 1 or 2");
            auto& a = actors_[size_t(cue.actor_id - 1)];
            const auto found = std::find(waterengine::runner::animation_keys.begin(),
                waterengine::runner::animation_keys.end(), std::string_view(cue.clip_name));
            int clip = found != waterengine::runner::animation_keys.end()
                ? a.clips[size_t(found - waterengine::runner::animation_keys.begin())] : index(a, cue.clip_name);
            if (clip < 0) {
                if (reported_missing_.insert(cue.clip_name).second)
                    std::cerr << "RUNNER_ANIMATION_MISSING requested=" << cue.clip_name
                              << " seat=" << cue.actor_id << " role=" << selection.roster[size_t(cue.actor_id-1)] << '\n';
                continue; // keep actual pose visible if an optional Lua cue references unavailable content
            }
            a.cue = clip;
            Playback play = found != waterengine::runner::animation_keys.end()
                ? a.rules[size_t(found - waterengine::runner::animation_keys.begin())] : Playback{};
            play.fade_ms = cue.fade_ms;
            play.loop = false; // historical cue is one-shot, unlike standing/walking pose
            if (cue.options) {
                const auto& p = *cue.options;
                play.start = p.start; play.finish = p.finish; play.speed = p.speed; play.loop = p.loop;
            }
            const auto span = a.animator->getAnimationDuration(size_t(clip)) * (play.finish-play.start) / play.speed;
            a.cue_until = visual_tick + std::max(1u,uint32_t(std::ceil(std::min(10.f,span)*60.f)));
            set_clip(a, clip, visual_tick, play, true);
            if (verify_visuals_) std::cout << "RUNNER_ANIMATION_CUE seat=" << cue.actor_id
                                           << " clip=" << cue.clip_name << " speed=" << play.speed
                                           << " interval=" << play.start << ':' << play.finish << '\n';
        }
        lua.clear_anim_cues();

        for (size_t i = 0; i < actors_.size(); ++i) {
            auto& a = actors_[i];
            const bool moving = !reset && (world_frozen_ ? a.pose==WE_POSE_WALK : frame.x[i]!=last_.x[i] || frame.z[i]!=last_.z[i]);
            const bool hit = frame.hp[i] < last_.hp[i] && !reset;
            if (hit) {
                a.hit_until = feedback_tick + 12;
                if (!manifest_.confirmed_contact_feedback && !confirmed_provider_ && sound.new_tick()) {
                    a.fx_hit = feedback_tick + 13;
                    if (manifest_.audio.contains("hit")) sound.play("hit", .8f);
                }
            }
            if ((i == 0 && (input.pressed & 7u)) || (!reset && frame.hp[1 - i] < last_.hp[1 - i]))
                a.attack_until = feedback_tick + 16;
            const auto previous_pose = a.pose;
            const auto previous_serial = a.action_serial;
            if (selection.pose) {
                a.pose = selection.pose->pose[i];
                a.action_serial = selection.pose->action_serial[i];
                if (a.pose == WE_POSE_IDLE && moving) a.pose = WE_POSE_WALK;
            } else a.pose = frame.hp[i] == 0 ? WE_POSE_KO : feedback_tick < a.hit_until ? WE_POSE_HIT :
                feedback_tick < a.attack_until ? WE_POSE_ATTACK : moving ? WE_POSE_WALK : WE_POSE_IDLE;
            const size_t key = a.pose;
            const auto* motion=selection.motion ? &selection.motion->actors[i] : nullptr;
            a.elevation=motion && (motion->flags&WE_MOTION_HAS_HEIGHT)
                ? motion->y/waterengine::runner::effect_units_per_meter : 0.f;
            const auto last_age=a.authoritative_age;
            const auto last_motion=a.motion_kind, last_motion_serial=a.motion_serial;
            a.authoritative_age.reset();
            a.motion_kind=WE_MOTION_UNKNOWN; a.motion_serial=0;
            const bool contact = selection.pose ?
                (selection.pose->flags[i] & WE_VISUAL_CONTACT_ACTIVE) != 0 : key == WE_POSE_ATTACK;
            if (sound.new_tick() && contact && (!a.contact_active || previous_serial != a.action_serial))
                a.fx_slash = feedback_tick + 13;
            a.contact_active = contact;
            bool sample_direct_exact=false;
            if (key == WE_POSE_KO || visual_tick >= a.cue_until) {
                int clip = a.clips[key];
                if (key==WE_POSE_DODGE && a.dodge_right_clip>=0 && selection.pose &&
                    (selection.pose->flags[i]&WE_VISUAL_DODGE_RIGHT))
                    clip=a.dodge_right_clip;
                size_t rule = key;
                if (clip < 0) {
                    const auto fallback = key == WE_POSE_DOWN ? WE_POSE_KO :
                        key == WE_POSE_RISE || key == WE_POSE_DODGE ? WE_POSE_WALK :
                        key == WE_POSE_GUARD || key == WE_POSE_CHARGE ? WE_POSE_IDLE : WE_POSE_ATTACK;
                    clip = a.clips[fallback];
                    rule = fallback;
                }
                uint32_t slot=0;
                if (selection.confirmed && (key==WE_POSE_ATTACK || key==WE_POSE_ATTACK_2 ||
                        key==WE_POSE_ATTACK_3 || key==WE_POSE_ATTACK_4 || key==WE_POSE_CAST)) {
                    slot=selection.confirmed->action_slot[i];
                    if (const auto mapped=a.skill_clips.find(slot);mapped!=a.skill_clips.end()) {
                        clip=mapped->second;
                        rule=key;
                    }
                }
                bool restart = previous_serial != a.action_serial && key != WE_POSE_IDLE && key != WE_POSE_WALK;
                auto play=a.rules[rule];
                const auto locomotion=frame.hp[i] ? waterengine::runner::render_locomotion(uint32_t(key),motion)
                                                   : uint32_t(WE_MOTION_UNKNOWN);
                if (locomotion!=WE_MOTION_UNKNOWN && a.motion_clips[locomotion]>=0) {
                    clip=a.motion_clips[locomotion];
                    a.motion_kind=locomotion; a.motion_serial=motion->motion_serial;
                    a.authoritative_age=float(motion->motion_tick)/60.f;
                    play={}; play.fade_ms=200;
                    play.loop=locomotion==WE_MOTION_IDLE || locomotion==WE_MOTION_WALK ||
                        locomotion==WE_MOTION_RUN || locomotion==WE_MOTION_BACK_WALK ||
                        locomotion==WE_MOTION_BACK_RUN || locomotion==WE_MOTION_AIR || locomotion==WE_MOTION_FLIGHT;
                    restart=last_motion!=locomotion || last_motion_serial!=motion->motion_serial;
                    if (verify_visuals_ && (reset || restart)) {
                        std::cout << "RUNNER_AUTHORITATIVE_MOTION tick=" << frame.tick << " seat=" << i+1
                            << " state=" << waterengine::runner::locomotion_keys[locomotion]
                            << " serial=" << motion->motion_serial << " age_ticks=" << motion->motion_tick
                            << " y_m=" << a.elevation << " facing_cdeg=" << motion->yaw_centidegrees
                            << " grounded=" << bool(motion->flags&WE_MOTION_GROUNDED)
                            << " clip=" << a.animator->getAnimationName(size_t(clip)) << '\n';
                    }
                }
                auto action_age=waterengine::runner::read_action_age(selection.pose ? &*selection.pose : nullptr,
                                                                       i,uint32_t(key),frame);
                if (selection.direct_seat && selection.pose && selection.pose->pose[i]==key &&
                    (selection.pose->flags[i] & WE_VISUAL_ACTION_TICK_AUTHORITATIVE))
                    action_age=selection.pose->action_tick[i]; // keep the confirmed swing sample at terminal Tick
                sample_direct_exact=selection.direct_seat && (action_age.has_value() || key==WE_POSE_KO);
                if (selection.direct_seat && key==WE_POSE_KO)
                    a.authoritative_age=float(ending_visual_ticks_)/60.f; // begin at zero on first terminal render
                if (!a.authoritative_age && action_age) a.authoritative_age=float(*action_age)/60.f;
                const auto before=a.clip;
                const auto before_play=a.playback;
                const auto before_elapsed=visual_tick-a.start;
                set_clip(a,clip,visual_tick,play,restart);
                const bool changed=before!=clip || before_play!=play;
                if (changed) {
                    const auto current=before<0 ? std::nullopt : std::optional{float(before_elapsed)/60.f};
                    a.previous_authoritative_age=last_age ? last_age : a.authoritative_age ? current : std::nullopt;
                }
                if (restart || changed || !last_age || !a.authoritative_age) a.authoritative_blend_start=a.authoritative_age;
                if (verify_visuals_ && action_age) std::cout << "RUNNER_ACTION_CLOCK tick=" << frame.tick
                    << " seat=" << i+1 << " serial=" << a.action_serial << " age_ticks=" << *action_age
                    << " fade_age_s=" << std::max(0.f,*a.authoritative_age-a.authoritative_blend_start.value_or(*a.authoritative_age))
                    << " clip=" << a.animator->getAnimationName(size_t(clip)) << '\n';
                if (verify_visuals_ && (reset || previous_pose != a.pose || previous_serial != a.action_serial))
                    std::cout << "RUNNER_VISUAL_ACTION tick=" << frame.tick << " seat=" << i+1
                              << " role=" << selection.roster[i] << " pose=" << waterengine::runner::animation_keys[key]
                              << " clip=" << a.animator->getAnimationName(size_t(clip))
                              << " skill_slot=" << slot << " hp=" << frame.hp[i] << " x=" << frame.x[i] << " z=" << frame.z[i] << '\n';
            }
            const auto dx = (float(frame.x[1 - i]) - float(frame.x[i]));
            const auto dz = (float(frame.z[1 - i]) - float(frame.z[i]));
            if (motion && (motion->flags&WE_MOTION_HAS_FACING))
                a.yaw=float(waterengine::runner::SeatFollowController::rad(motion->yaw_centidegrees*.01));
            else if (dx != 0 || dz != 0) a.yaw = std::atan2(dx, dz);
            transform(a, {frame.x[i] / 6000.0f, .02f+a.elevation, frame.z[i] / 6000.0f});
            const auto t = float(visual_tick - a.start) / 60.0f;
            const auto duration = a.animator->getAnimationDuration(size_t(a.clip));
            const auto fade_t=a.authoritative_age && a.authoritative_blend_start
                ? std::max(0.f,*a.authoritative_age-*a.authoritative_blend_start) : t;
            a.confirmed_anim_time=sample(a.playback,duration,a.authoritative_age.value_or(t));
            auto& slow=slow_actors_[i];
            if (slow_sample_.holding && slow.clip<0 && !a.playback.loop && a.playback.speed>0.f &&
                (a.pose==WE_POSE_ATTACK || a.pose==WE_POSE_DODGE)) {
                // Reserve some playable clip after the hold. Scale the *whole* slow path
                // once, so a fast-authored dodge never hits the clip end mid-effect.
                const float remaining=std::max(0.f,duration*a.playback.finish-a.confirmed_anim_time);
                const float max_lead=slow_motion_.max_lead_ticks()/60.f;
                const float scale=max_lead>0.f ?
                    std::min(1.f,.92f*remaining/(max_lead*a.playback.speed)):0.f;
                slow={a.clip,a.action_serial,scale};
            }
            const bool slow_action=slow_sample_.active && slow.clip==a.clip && slow.serial==a.action_serial;
            const float lead=slow_action ? slow_sample_.lead_ticks*slow.scale/60.f : 0.f;
            const float displayed_anim_time=slow_action ?
                sample(a.playback,duration,a.authoritative_age.value_or(t)+lead):a.confirmed_anim_time;
            a.confirmed_fade_alpha=-1;
            a.animator->applyAnimation(size_t(a.clip),displayed_anim_time);
            if (verify_visuals_ && slow_sample_.active && frame.tick!=last_.tick)
                std::cout<<"RUNNER_SLOW_MOTION_SAMPLE actor="<<i+1<<" tick="<<frame.tick
                         <<" combat="<<feedback_tick<<" auth_anim="<<a.confirmed_anim_time
                         <<" visible_anim="<<displayed_anim_time<<" holding="<<world_frozen_<<'\n';
            if (verify_visuals_ && sample_direct_exact) std::cout << "RUNNER_DIRECT_POSE tick=" << frame.tick
                << " seat=" << i+1 << " action=" << a.action_serial << " age=" << a.authoritative_age.value_or(t)
                << " terminal_age=" << ending_visual_ticks_ << " clip=" << a.animator->getAnimationName(size_t(a.clip)) << '\n';
            if (!sample_direct_exact && a.previous_clip >= 0 && fade_t * 1000.0f < float(a.fade_ms)) {
                const auto before = a.animator->getAnimationDuration(size_t(a.previous_clip));
                const auto age = a.previous_authoritative_age ? *a.previous_authoritative_age + fade_t
                    : float(visual_tick - a.previous_start) / 60.0f;
                a.confirmed_fade_time=sample(a.previous_playback,before,age);
                a.confirmed_fade_alpha=std::min(1.f,(fade_t+lead)*1000.0f/float(a.fade_ms));
                a.animator->applyCrossFade(size_t(a.previous_clip),a.confirmed_fade_time,a.confirmed_fade_alpha);
            }
            if(!world_frozen_) spring_update(a,1.f/60.f);
            a.animator->updateBoneMatrices();
            pose_attachment(i);
            if (verify_visuals_ && motion) std::cout << "RUNNER_MOTION_SOURCE round=" << frame.round
                << " tick=" << frame.tick << " seat=" << i+1 << " x=" << frame.x[i] << " y=" << motion->y
                << " z=" << frame.z[i] << " rendered_y_m=" << a.elevation << " flags=" << motion->flags
                << " grounded=" << bool(motion->flags&WE_MOTION_GROUNDED)
                << " source_locomotion=" << waterengine::runner::locomotion_keys[motion->locomotion]
                << " source_age=" << motion->motion_tick << " source_serial=" << motion->motion_serial
                << " facing_cdeg=" << motion->yaw_centidegrees << " visual_pose=" << waterengine::runner::animation_keys[key]
                << " clip=" << (a.motion_kind==WE_MOTION_UNKNOWN ? "fallback" : "authoritative")
                << " render_clip=" << std::quoted(a.animator->getAnimationName(size_t(a.clip))) << '\n';
        }
        seat_render_track_.push({runner_actor_anchor(frame,0,0),runner_actor_anchor(frame,1,0)},uint32_t(feedback_tick),reset);
        update_declaration_dim(selection,frame);
        if (selection.confirmed && !selection.paused) {
            const auto& snapshot = *selection.confirmed;
            confirmed_events_.advance(selection.generation,frame.round,snapshot.confirmed_tick);
            for (size_t i=0;i<snapshot.event_count;++i) {
                const auto& event=snapshot.events[i];
                if (!confirmed_events_.take(event,snapshot.confirmed_tick)) continue;
                if(event.kind==WE_PRESENT_EVENT_MELEE_CLASH) {
                    if(const auto& profile=manifest_.melee_clash_feedback) {
                        const auto tint=[&](uint32_t seat,uint32_t slot) {
                            const auto& c=manifest_.characters.at(selection.roster[seat-1]);
                            if(const auto it=c.action_effects.find(slot);it!=c.action_effects.end())
                                for(const auto& layer:it->second)
                                    if(const auto effect=manifest_.effects.find(layer.effect);effect!=manifest_.effects.end())
                                        return effect->second.rgb;
                            return c.effect_rgb;
                        };
                        const std::array tints{tint(event.source,event.action_slot),tint(event.target,(event.reserved>>8)&255u)};
                        const bool visible=melee_clash_.take(event,presentation_step_,tints,profile->reduced_flash);
                        const bool audio=!profile->audio.empty() && profile->gain_percent>0;
                        if(audio) sound.play(profile->audio,profile->gain_percent*.01f);
                        if(verify_visuals_) std::cout<<"RUNNER_CLASH tick="<<event.tick<<" observed="<<frame.tick
                            <<" id="<<event.id_hi<<':'<<event.id_lo<<" grade="<<(event.reserved&255u)
                            <<" slots="<<event.action_slot<<','<<((event.reserved>>8)&255u)
                            <<" position="<<(visible ? (event.flags&WE_PRESENT_EVENT_CLASH_PROXY?"sample_proxy":"shared_hulls") : "none")
                            <<" xyz="<<event.x<<','<<event.y<<','<<event.z
                            <<" audio="<<(audio?profile->audio:"none")<<" reduced="<<profile->reduced_flash<<'\n';
                    }
                    continue;
                }
                // Dodge / perfect-dodge events are consumed by the Lua flow state
                // (action flags), not by the hit-feedback profile tables.
                if (event.kind > WE_PRESENT_EVENT_GRAZE) continue;
                using namespace waterengine::runner;
                const auto* selected=&manifest_.combat_feedback[event.kind];
                if (event.source && event.source<=actors_.size() && event.action_slot) {
                    const auto& authored=manifest_.characters.at(selection.roster[event.source-1]).skill_feedback;
                    if (const auto skill=authored.find(event.action_slot);skill!=authored.end() && skill->second[event.kind])
                        selected=&*skill->second[event.kind];
                }
                const auto& defaults=manifest_.combat_feedback[event.kind];
                auto mapping=*selected;
                const bool from_skill=selected!=&defaults;
                if (manifest_.confirmed_contact_feedback && from_skill) {
                    if(mapping.effect.empty()) mapping.effect=defaults.effect;
                    if(mapping.audio.empty()) mapping.audio=defaults.audio;
                    if(!mapping.gain_authored) mapping.gain_percent=defaults.gain_percent;
                    if(mapping.socket.empty() && selected->effect.empty()) {
                        mapping.socket=defaults.socket; mapping.source_socket=defaults.source_socket;
                    }
                    if(!mapping.strength) mapping.strength=defaults.strength;
                }
                EffectActorAnchors anchors{};
                for (size_t seat=0;seat<actors_.size();++seat) if (actors_[seat].asset)
                    anchors[seat]=effect_frame_anchor(frame.x[seat],frame.z[seat],actors_[seat].elevation+actors_[seat].height*.48f);
                const auto position=resolve_effect_position(event,anchors,feedback_socket(event,frame,mapping));
                const auto facing=manifest_.confirmed_contact_feedback ? fallback_effect_yaw(event,anchors):std::nullopt;
                const unsigned strength=mapping.strength.value_or(event.kind==WE_PRESENT_EVENT_HIT?1u:0u);
                constexpr std::array scale{.86f,1.f,1.14f};
                bool spawned=false;
                if (!mapping.effect.empty() && position) {
                    const auto& effect=manifest_.effects.at(mapping.effect);
                    spawned=enqueue_effect(effect,position.position,facing.value_or(0.f),
                        combat_tick_.value_or(presentation_step_+1),manifest_.confirmed_contact_feedback?scale[strength]:1.f);
                } else if (event.kind==WE_PRESENT_EVENT_HIT && event.target && event.target<=actors_.size()) {
                    actors_[event.target-1].fx_hit=feedback_tick+13;
                }
                const bool fallback_hit_audio=mapping.audio.empty() && event.kind==WE_PRESENT_EVENT_HIT && manifest_.audio.contains("hit") &&
                    (!manifest_.confirmed_contact_feedback || mapping.gain_percent>0);
                if (!mapping.audio.empty() && mapping.gain_percent>0) sound.play(mapping.audio,mapping.gain_percent*.01f);
                else if (fallback_hit_audio && (!manifest_.confirmed_contact_feedback || mapping.gain_percent>0))
                    sound.play("hit",manifest_.confirmed_contact_feedback?mapping.gain_percent*.01f:.8f);
                if (verify_visuals_) std::cout << "RUNNER_CONFIRMED_EVENT tick=" << event.tick
                    << " observed=" << frame.tick << " id=" << event.id_hi << ':' << event.id_lo
                    << " kind=" << event.kind << " source=" << event.source << " target=" << event.target
                    << " skill_slot=" << event.action_slot << " effect=" << mapping.effect
                    << " audio=" << (fallback_hit_audio ? std::string_view("hit") : mapping.gain_percent>0 ? std::string_view(mapping.audio) : std::string_view{}) << " flags=" << event.flags
                    << " position_source=" << effect_position_source_name(position.source)
                    << " x_m=" << position.position.x << " y_m=" << position.position.y << " z_m=" << position.position.z
                    << " spawned=" << spawned
                    << " feedback=" << (from_skill ? "skill" : "global")
                    << " strength=" << strength << " gain_percent=" << mapping.gain_percent
                    << " yaw_source=" << (facing ? "actor_line_estimate" : "missing")
                    << " yaw=" << facing.value_or(0.f) << '\n';
            }
        }
        update_projectile_surfaces(selection,frame,sound);
        if(verify_visuals_ && selection.clock && (world_frozen_ || before_frozen) && frame.tick!=last_.tick)
            std::cout<<"RUNNER_WORLD_CLOCK seat="<<selection.direct_seat<<" tick="<<frame.tick
                     <<" combat_tick="<<*combat_tick_<<" freeze_remaining="<<selection.clock->freeze_remaining
                     <<" frozen="<<world_frozen_<<" anim0="<<actors_[0].confirmed_anim_time
                     <<" anim1="<<actors_[1].confirmed_anim_time<<" x0="<<frame.x[0]<<" x1="<<frame.x[1]
                     <<" z0="<<frame.z[0]<<" z1="<<frame.z[1]<<" hp0="<<frame.hp[0]<<" hp1="<<frame.hp[1]<<'\n';
        last_ = frame;
    }

    bool world_frozen() const noexcept {return world_frozen_;}

    uint8_t cinema_black() const {
        return cinema_sample_ ? uint8_t(std::lround(255.f*cinema_sample_->opacity_black)) : 0;
    }

    bool preview(const waterengine::script::UiFrame& ui) {
        plate_requested_=nullptr;
        world_cards_request_=nullptr;
        cloud_sea_request_=nullptr;
        style_front_request_=nullptr;
        plate_tick_.reset();
        exposure_count_=0;
        stage_link_cues_.clear();
        exposure_paused_=ui.preview_paused;
        const bool had_authored_cinema=bool(cinema_sample_);
        cinema_sample_.reset();
        cinema_follow_.reset();
        if (!ui.cinema_tick) cinema_report_.reset();
        if ((!ui.preview_fighter && ui.preview_arena.empty()) || manifest_.levels.empty()) return false;
        if (ui.preview_fighter && !manifest_.characters.contains(*ui.preview_fighter)) return false;
        const auto level = ui.preview_arena.empty() ? manifest_.levels.begin() : manifest_.levels.find(ui.preview_arena);
        if (level == manifest_.levels.end()) return false;
        const auto id = ui.preview_fighter.value_or(0);
        if(!id&&ui.cinema_tick&&level->second.world_cards&&level->second.world_cards->enabled){
            world_cards_request_=&*level->second.world_cards;world_cards_tick_=*ui.cinema_tick;
        }
        if(!id&&ui.cinema_tick&&level->second.cloud_sea&&level->second.cloud_sea->enabled){
            cloud_sea_request_=&*level->second.cloud_sea;cloud_sea_tick_=*ui.cinema_tick;
        }
        if(!id && ui.cinema_tick && level->second.style_front && level->second.style_front->enabled){
            style_front_request_=&*level->second.style_front;style_front_tick_=*ui.cinema_tick;
        }
        if(!id && ui.cinema_tick && level->second.plate_show){
            plate_requested_=&*level->second.plate_show;
            plate_tick_=ui.cinema_tick;
        }
        const bool streamed=ui.preview_deferred && id;
        const bool leaving_ready=desired_preview_==preview_id_ && !pending_preview_ && !failed_preview_;
        if (!streamed && pending_preview_) abandon_preview();
        if (desired_preview_!=id) {
            failed_preview_=0;
            // Returning to the current resident actor is a warm hit as well.
            if (id==preview_id_) preview_reveal_ns_=0;
        }
        desired_preview_=id;
        streamed_preview_=streamed;
        // Leaving a show returns pooled glTF morph/joint state to its original defaults.
        const bool changed_scene = (had_authored_cinema&&!ui.cinema_tick) || !preview_mode_ || !level_.asset ||
                                   (!streamed && preview_id_!=id) || level_id_!=level->first;
        const bool changed_epoch = preview_epoch_ != ui.preview_epoch;
        if (held_preview_ && presentation_step_>held_preview_->until_step) discard_held_preview();
        if (changed_scene || changed_epoch) {
            preview_tick_ = 0;
            director_.reset();
            if (!changed_scene) { // No GLB reload just to replay the same preview.
                script_effects_ = {};
                effects_.hide_all();
            }
        } else if (!ui.preview_paused) ++preview_tick_;
        preview_epoch_ = ui.preview_epoch;
        if (changed_scene) {
            const auto begin=profile_preview_?SDL_GetTicksNS():0;
            // Keep only the selected, fully loaded body across a fighter-less
            // interstitial. The normal background, old weapon and warm actor
            // still leave on transition; a changed/failed selection cannot carry.
            std::optional<HeldPreview> carry;
            if (!id && preview_mode_ && preview_id_ && actors_[0].asset &&
                handover_version_ && leaving_ready) {
                const auto& def=manifest_.characters.at(preview_id_);
                if (def.material_overrides.empty() && preview_file_identity(def.model)==handover_version_)
                    carry=HeldPreview{detach_ready_preview(),preview_id_,*handover_version_,presentation_step_+480};
            }
            release();
            held_preview_=std::move(carry);
            const auto freed=profile_preview_?SDL_GetTicksNS():0;
            set_environment(level->second.environment ? &*level->second.environment : nullptr);
            if (profile_preview_) std::cout << "RUNNER_PREVIEW_TIMING switch=" << id
                << " release_us=" << (freed-begin)/1000 << " environment_us=" << (SDL_GetTicksNS()-freed)/1000 << '\n';
            profiling_model_=profile_preview_;
            load_level_model(level->second);
            transform(level_, {0,0,0});
            if (id && !streamed) {
                const auto& def = manifest_.characters.at(id);
                const auto version=preview_file_identity(def.model);
                load_character(actors_[0], def);
                record_preview_handover(def,version);
                if (preview_attachment(def)) stage_attachment(0,def);
            }
            preview_mode_ = true;
            camera_seeded_ = false;
            preview_id_ = streamed?0:id;
            level_id_ = level->first;
            profiling_model_=false;
            if (!streamed) {
                std::cout << "RUNNER_PREVIEW_READY fighter=" << id << " level=" << level_id_ << '\n';
                if (id==0 && level->second.preview_camera && verify_visuals_) {
                    const auto& shot=*level->second.preview_camera;
                    std::cout << "RUNNER_LEVEL_PREVIEW_CAMERA level=" << level_id_
                        << " eye_cm=" << shot.eye_cm[0] << "," << shot.eye_cm[1] << "," << shot.eye_cm[2]
                        << " target_cm=" << shot.target_cm[0] << "," << shot.target_cm[1] << "," << shot.target_cm[2]
                        << " fov=" << shot.fov_degrees << '\n';
                }
            }
        }
        // Only interactive character inspection, never arena or roster previews.
        inspection_view(legacy_view_ && id && ui.preview_pointer.has_value());
        staged_preview_=streamed && ui.preview_standin;
        if (ui.first_person != first_person_) {
            if (ui.first_person) {
                const auto& fp=*ui.first_person;
                std::cout << "RUNNER_FIRST_PERSON_CAMERA eye=" << fp.eye.x << ',' << fp.eye.y << ',' << fp.eye.z
                          << " target=" << fp.target.x << ',' << fp.target.y << ',' << fp.target.z
                          << " fov=" << fp.fov_deg << " capture_mouse=" << fp.capture_mouse
                          << " capture_keys=" << fp.capture_keys << '\n';
            } else {
                std::cout << "RUNNER_FIRST_PERSON_CAMERA off\n";
            }
            first_person_=ui.first_person;
        }
        if (streamed) update_preview(id);
        set_preview_hidden(staged_preview_ && desired_preview_!=preview_id_);
        vfx_timeline_=ui.vfx_timeline;
        if(const auto& show=level->second.show_timeline;ui.cinema_tick && show){
            cinema_sample_=show->at(*ui.cinema_tick);
            preview_tick_=cinema_sample_->tick;
            cinema_follow_=ui.cinema_focus_model;
            if(ui.cinema_look){
                const auto& p=*ui.cinema_look;
                const waterengine::runner::cinema::LookOffset add{p.yaw_deg,p.pitch_deg,p.pan_m,p.zoom};
                cinema_sample_->camera=waterengine::runner::cinema::apply_look(cinema_sample_->camera,add);
                if(verify_visuals_ && !(add==waterengine::runner::cinema::LookOffset{}))
                    std::cout<<"RUNNER_CINEMA_LOOK tick="<<cinema_sample_->tick
                        <<" yaw="<<p.yaw_deg<<" pitch="<<p.pitch_deg<<" pan="<<p.pan_m<<" zoom="<<p.zoom<<'\n';
            }
            // A seek must not cull on a camera left over from a different key.
            cull_camera_=nullptr;
            if (verify_visuals_ && (!cinema_report_ || cinema_report_->first!=preview_tick_ ||
                                    cinema_report_->second!=level_id_)) {
                const auto& p=*cinema_sample_;
                std::cout<<"RUNNER_CINEMA tick="<<p.tick<<" level="<<level_id_<<" shot="<<p.shot
                    <<" chapter="<<(p.chapter<0?"none":show->chapter_ids[size_t(p.chapter)])
                    <<" phrase="<<(p.phrase<0?"none":show->phrase_ids[size_t(p.phrase)])
                    <<" black="<<p.opacity_black<<" lens="<<p.enabled_lens
                    <<" focal_mm="<<p.camera.focal_mm<<" fstop="<<p.camera.fstop
                    <<" focus_m="<<p.camera.focus_m<<" ev="<<p.camera.exposure_ev
                    <<" eye="<<p.camera.eye[0]<<','<<p.camera.eye[1]<<','<<p.camera.eye[2]<<'\n';
                cinema_report_=std::pair{p.tick,level_id_};
            }
        }
        sync_footstep_plant_inputs(level->second.show_footsteps?&*level->second.show_footsteps:nullptr);
        if(cinema_sample_ && !level->second.show_timeline->models.empty()){
            auto cues=ui.scene_models;
            for(const auto& track:level->second.show_timeline->models){
                const auto it=std::find_if(cues.begin(),cues.end(),[&](const auto& q){return q.id==track.slot;});
                if(it==cues.end())continue;
                const auto a=waterengine::runner::cinema::sample_model(track.keys,cinema_sample_->tick,track.curve);
                it->x=a[0];it->y=a[1];it->z=a[2];it->yaw_deg=a[3];it->pitch_deg=a[4];it->roll_deg=a[5];it->scale=a[6];
                if(!track.clip.empty()){
                    it->clip=track.clip; it->tick=uint32_t(std::lround(a[7])); it->loop=false;
                }
            }
            sync_scene_models(cues,ui.scene_region);
        }else sync_scene_models(ui.scene_models,ui.scene_region);
        cinema_focus_world_.reset();
        if(cinema_sample_ && cinema_follow_) {
            const auto s=script_scene_models_.find(*cinema_follow_);
            if(s!=script_scene_models_.end() && s->second.visible){
                const auto& slot=s->second;
                const auto at=slot.world*filament::math::float4{
                    slot.bound_center.x,slot.bound_center.y,slot.bound_center.z,1.f};
                cinema_focus_world_=waterengine::runner::cinema::Vector3{at.x,at.y,at.z};
            }
        }
        if (!preview_id_ || preview_hidden_) return true;
        auto& a = actors_[0];
        const auto& opt=manifest_.characters.at(preview_id_).preview;
        const float age = static_cast<float>(preview_tick_) / 60.f;
        a.yaw = opt ? std::fmod(opt->yaw_degrees+age*opt->spin_degrees_per_second,360.f)*.01745329252f : -.24f;
        if (ui.preview_rotation && preview_id_==id) {
            using namespace filament::math;
            auto& tm=engine_.getTransformManager();
            const auto& r=*ui.preview_rotation;
            const auto pivot=float3{0,r.pivot_y,0};
            constexpr float rad=.01745329252f;
            const auto scale=mat4f::scaling(float3{a.scale,a.scale,a.scale});
            const auto yaw=mat4f::rotation(a.yaw+a.model_yaw+r.yaw_deg*rad,float3{0,1,0});
            const auto pitch=mat4f::rotation(r.pitch_deg*rad,float3{1,0,0});
            tm.setTransform(tm.getInstance(a.asset->getRoot()),mat4f::translation(pivot)*pitch*
                mat4f::translation(float3{0,a.offset_y,0}-pivot)*yaw*scale);
        } else transform(a,{0,0,0});
        auto clip = a.clips[0];
        auto play=a.rules[0];
        if (opt && !opt->animation.empty()) {
            const auto found=std::find(waterengine::runner::animation_keys.begin(),
                                       waterengine::runner::animation_keys.end(),opt->animation);
            const auto id=found==waterengine::runner::animation_keys.end() ? index(a,opt->animation)
                : a.clips[size_t(found-waterengine::runner::animation_keys.begin())];
            if (id>=0) {
                clip=id;
                if (found!=waterengine::runner::animation_keys.end())
                    play=a.rules[size_t(found-waterengine::runner::animation_keys.begin())];
                play.loop=opt->loop;
            } else if (reported_missing_.insert("preview:"+opt->animation).second) {
                std::cerr << "RUNNER_ANIMATION_MISSING preview=" << opt->animation << '\n';
            }
        }
        const float duration = a.animator->getAnimationDuration(clip);
        const auto pose_time=sample(play,duration,age);
        a.animator->applyAnimation(clip,pose_time);
        if (preview_object_exposure_enabled() && !exposure_paused_ && !a.spring.chain_count())
            record_exposure_pose(a.animator,size_t(clip),play,duration,age,pose_time,true);
        if (verify_visuals_ && opt && !opt->animation.empty() &&
                (preview_tick_==0 || (!play.loop && double(preview_tick_)==std::ceil(double(duration)*60.))))
            std::cout << "RUNNER_PREVIEW_POSE fighter=" << preview_id_ << " clip="
                      << std::quoted(a.animator->getAnimationName(size_t(clip))) << " loop=" << play.loop
                      << " age=" << age << " sample=" << pose_time << " duration=" << duration
                      << " attached=" << bool(attachments_[0].asset) << '\n';
        spring_update(a,1.f/60.f);
        a.animator->updateBoneMatrices();
        pose_attachment(0);
        return true;
    }

    // Pure Lua-authorable presentation; this never creates simulation actors.
    // Scene models share one gltfio::FilamentAsset per (role, pbr) and allocate cheap
    // FilamentInstance clones (own transform/animator/material instances, shared vertex buffers,
    // textures and materials). A pool asset keeps its source data so createInstance() stays
    // available; instances are recycled through pool.free_list instead of being destroyed.
    void sync_scene_models(const std::vector<waterengine::script::SceneModelCue>& cues,
                           const std::string& active_region) {
        scene_coverage_=false;
        using namespace filament::math;
        // W1-b: new FilamentInstance creation is spread across frames (512/frame) and draws are
        // frustum-culled per instance using the last camera's Filament frustum. Author intent
        // (visible=) is kept separate from scene membership (drawn=).
        // W1-d: when a named region is active, scene_models whose character carries a different
        // non-empty region are skipped (not loaded/drawn); pools that only serve inactive regions
        // are unloaded when the region changes.
        constexpr unsigned kSpawnBudget=512;
        const auto region_allows=[&](uint32_t model) {
            if (active_region.empty()) return true;
            const auto* def=scene_model_definition(model);
            return !def || def->region.empty() || def->region==active_region;
        };
        // W1-e: no per-frame unordered_map/set of all cues. Mark loaded slots, walk cues once
        // (update existing, create missing within budget), then drop unseen slots. Pool sweeps
        // only run when the active region changes, which removes thousands of hash allocations
        // and lookups per frame from the 60 Hz work budget on valley/cave-sized scenes.
        for (auto& [id,slot]:script_scene_models_) slot.seen=false;
        const bool region_changed=scene_model_region_!=active_region;
        if (region_changed) { scene_model_region_=active_region;world_failed_.clear(); }
        unsigned new_uploads=0, spawned=0, upload_bytes=0, world_degraded=0;
        if(manifest_.world_pack && manifest_.world_pack->enabled)
            new_uploads=pump_world_pool(cues,active_region,upload_bytes);
        namespace charstage=waterengine::desktop::character_stage;
        unsigned staged_actors=0, stage_pool_setups=0;
        size_t region_culled=0;
        for (const auto& q:cues) {
            auto it=script_scene_models_.find(q.id);
            if (it!=script_scene_models_.end()) {
                auto& slot=it->second;
                if (slot.role!=q.model || bool(slot.pbr)!=bool(q.pbr) || !region_allows(slot.role)) {
                    release_scene_model(slot);
                    script_scene_models_.erase(it);
                    it=script_scene_models_.end();
                } else slot.seen=true;
            }
            if (it==script_scene_models_.end()) {
                const auto* def=scene_model_definition(q.model);
                if (!def) {
                    if (!reported_scene_model_) {
                        std::cerr << "RUNNER_SCENE_MODEL_UNKNOWN model=" << q.model << '\n';
                        reported_scene_model_=true;
                    }
                    continue;
                }
                if (!region_allows(q.model)) { ++region_culled; continue; }
                const auto key=std::pair{q.model, bool(q.pbr)};
                const auto existing=scene_model_pools_.find(key);
                const bool known_pool=existing!=scene_model_pools_.end();
                const bool batchable=known_pool && existing->second.batchable;
                const bool reuse=batchable || (known_pool && !existing->second.free_list.empty());
                const bool extra_morph=known_pool && !reuse && existing->second.morph;
                if ((!known_pool || extra_morph) && new_uploads>=2) continue;
                if(known_pool && existing->second.world_packed && !reuse && !batchable &&
                    existing->second.instances.size()>=manifest_.world_pack->limits.animated_instances) {
                    ++world_degraded;continue;
                }
                if (!reuse && spawned>=kSpawnBudget) continue; // spread instance creation over frames
                const auto fighter=manifest_.characters.find(q.model);
                static const std::array<std::string,WE_POSE_COUNT> no_animation{};
                const auto& animations=fighter==manifest_.characters.end()?no_animation:fighter->second.animations;
                auto [pool,created]=ensure_scene_model_pool(q.model,*def,animations,q.pbr);
                if(!pool)continue;
                if (created || extra_morph) {
                    ++new_uploads;
                    upload_bytes += static_cast<unsigned>(pool->bytes.size());
                }
                it=script_scene_models_.try_emplace(q.id).first;
                it->second.role=q.model; it->second.pbr=q.pbr;
                if (pool->batchable) acquire_scene_model_batch(*pool,it->second);
                else acquire_scene_model_instance(*pool,it->second);
                it->second.seen=true;
                if (!reuse) ++spawned;
                if (verify_visuals_) std::cout << "RUNNER_SCENE_MODEL_READY id=" << q.id
                    << " model=" << q.model << " pbr=" << bool(q.pbr&&pbr_loader_) << '\n';
            }
            auto& slot=it->second;
            slot.w14_has_socket=q.stage_socket.has_value();
            if (slot.pool) slot.pool->anim_tick=q.tick;
            slot.visible=q.visible;
            const float scale=slot.scale*q.scale;
            constexpr float kDeg=.01745329252f;
            const mat4f xform=
                mat4f::translation(float3{q.x,q.y+slot.offset_y*q.scale,q.z}) *
                mat4f::rotation(q.yaw_deg*kDeg+slot.model_yaw,float3{0,1,0}) *
                mat4f::rotation(q.pitch_deg*kDeg,float3{1,0,0}) *
                mat4f::rotation(q.roll_deg*kDeg,float3{0,0,1}) *
                mat4f::scaling(float3{scale,scale,scale});
            if(cinema_sample_ || q.stage_pose || q.stage_socket)slot.world=xform;
            bool in_frustum=true;
            if (cull_camera_) {
                const float4 center=xform*float4(slot.bound_center.x,slot.bound_center.y,slot.bound_center.z,1.f);
                in_frustum=cull_camera_->getFrustum().intersects(
                    float4(center.x,center.y,center.z,slot.bound_radius*scale));
            }
            if (slot.batch) {
                slot.world=xform; slot.in_frustum=in_frustum; slot.drawn=q.visible && in_frustum;
                if (slot.tint_rgb!=q.tint_rgb) {
                    const auto toLinear=[](float c) {
                        return c<=0.04045f ? c/12.92f : std::pow((c+0.055f)/1.055f,2.4f);
                    };
                    slot.tint_linear=float4{toLinear(float(q.tint_rgb>>16&255)/255.f),
                                            toLinear(float(q.tint_rgb>>8&255)/255.f),
                                            toLinear(float(q.tint_rgb&255)/255.f),1.f};
                    slot.tint_rgb=q.tint_rgb;
                }
                continue;
            }
            auto* rec=slot.instance;
            if (!rec || !rec->instance) continue;
            auto* instance=rec->instance;
            auto& tm=engine_.getTransformManager();
            tm.setTransform(tm.getInstance(instance->getRoot()),xform);
            set_scene_model_visible(slot,q.visible && in_frustum);
            scene_coverage_ |= rec->in_scene && rec->optical_coverage;
            if (!rec->base_colors.empty()) {
                if (slot.tint_rgb!=q.tint_rgb) {
                    const auto toLinear=[](float c) {
                        return c<=0.04045f ? c/12.92f : std::pow((c+0.055f)/1.055f,2.4f);
                    };
                    slot.tint_linear=float4{toLinear(float(q.tint_rgb>>16&255)/255.f),
                                            toLinear(float(q.tint_rgb>>8&255)/255.f),
                                            toLinear(float(q.tint_rgb&255)/255.f),1.f};
                    slot.tint_rgb=q.tint_rgb;
                }
                const float3 tint{slot.tint_linear.x,slot.tint_linear.y,slot.tint_linear.z};
                for (auto& entry:rec->base_colors) {
                    auto color=entry.color;
                    color.r*=tint.x; color.g*=tint.y; color.b*=tint.z;
                    entry.material->setParameter("baseColorFactor",color);
                }
            }
            if(rec->animator && slot.pool && q.stage_pose && q.visible) {
                const auto& p=*q.stage_pose;
                uint32_t stride=1;
                if(p.far_stride>1 && (cinema_sample_ || cull_camera_)){
                    const auto eye=cinema_sample_ ?
                        double3{cinema_sample_->camera.eye[0],cinema_sample_->camera.eye[1],cinema_sample_->camera.eye[2]} :
                        cull_camera_->getPosition();
                    const auto d=double3{q.x-eye.x,q.y-eye.y,q.z-eye.z};
                    const auto threshold=0.01*double(p.far_distance_cm);
                    if(dot(d,d)>=threshold*threshold)stride=p.far_stride;
                }
                auto result=charstage::Result::budget;
                if(staged_actors<charstage::max_active){
                    auto& pool=*slot.pool;
                    if(!pool.stage_checked && stage_pool_setups<charstage::max_new_pools){
                        ++stage_pool_setups; pool.stage_checked=true;
                        pool.stage=charstage::from_glb(pool.bytes);
                    }
                    if(pool.stage && !rec->stage_checked){
                        rec->stage_checked=true;
                        rec->stage=charstage::bind(*pool.stage,*instance,tm,engine_.getRenderableManager());
                    }
                    result=pool.stage && rec->stage?
                        charstage::apply(*pool.stage,*rec->stage,tm,engine_.getRenderableManager(),q,stride):
                        pool.stage_checked?charstage::Result::unsupported:charstage::Result::budget;
                }
                if(result==charstage::Result::applied || result==charstage::Result::held){
                    ++staged_actors;
                    if(verify_visuals_ && (q.tick%60==0 || !rec->stage_report)){
                        std::cout<<"RUNNER_CHARACTER_STAGE id="<<q.id<<" tick="<<q.tick
                            <<" sampled="<<rec->stage->quantized_tick<<" stride="<<stride<<" phase="<<p.phase_ticks
                            <<" blend="<<p.blend_percent<<" mask="<<p.weights.size()
                            <<" pose="<<charstage::pose_receipt(*rec->stage)
                            <<" result="<<charstage::message(result)<<'\n';
                        if(p.contacts){
                            const auto& r=rec->stage->contacts;
                            std::cout<<"RUNNER_CHARACTER_CONTACTS id="<<q.id<<" tick="<<q.tick
                                <<" result="<<charstage::contact_name(r.result)
                                <<" limbs="<<r.chains<<" max_error_mm="<<r.max_target_error_m*1000.0
                                <<" aim="<<r.aimed<<'\n';
                        }
                        rec->stage_report=true;
                    }
                    continue; // staged pose is applied once; do not mix in the legacy motion blur sampler
                }
                if(verify_visuals_ && !rec->stage_report){
                    std::cout<<"RUNNER_CHARACTER_STAGE id="<<q.id<<" fallback="<<charstage::message(result)<<'\n';
                    rec->stage_report=true;
                }
            }
            if(rec->animator && rec->stage && slot.pool && slot.pool->stage)
                charstage::restore(*slot.pool->stage,*rec->stage,tm,*rec->animator);
            const auto clip=q.clip.empty()?slot.clips[0]:animation_index(rec->animator,q.clip);
            const auto current=clip<0?slot.clips[0]:clip;
            if(cinema_sample_ && !q.clip.empty() && clip<0 &&
                    reported_missing_.insert("cinema:"+std::to_string(q.id)+":"+q.clip).second)
                std::cerr<<"RUNNER_CINEMA_CLIP_MISSING scene_model="<<q.id<<" clip="<<q.clip<<'\n';
            if (rec->animator && current>=0) {
                const float duration=rec->animator->getAnimationDuration(size_t(current));
                const float sec=float(q.tick)/60.f;
                if (duration>0) {
                    const float t=q.loop?std::fmod(sec,duration):std::min(sec,duration);
                    rec->animator->applyAnimation(size_t(current),t);
                    if (rec->in_scene && preview_object_exposure_enabled() && !exposure_paused_) {
                        Playback play{}; play.loop=q.loop;
                        record_exposure_pose(rec->animator,size_t(current),play,duration,sec,t);
                    }
                }
                rec->animator->updateBoneMatrices();
            }
        }
        // First resolve mounted roots, then make geometry from both already posed actors.
        // Socket simulation never participates in the battle or the stock preview Animator.
        auto& transforms=engine_.getTransformManager();
        const auto stage_slot=[&](uint32_t id)->ScriptSceneModel*{
            const auto it=script_scene_models_.find(id);
            if(it==script_scene_models_.end() || !it->second.seen || !it->second.instance || !it->second.visible)
                return nullptr;
            return &it->second;
        };
        const auto bone=[&](const ScriptSceneModel& s,const std::string& key)->std::optional<mat4f>{
            if(!s.pool || !s.pool->stage || !s.instance || !s.instance->stage)return {};
            return charstage::socket(*s.pool->stage,*s.instance->stage,s.world,key);
        };
        unsigned accepted_sockets=0;
        for(const auto& q:cues)if(q.stage_socket && q.visible && accepted_sockets<charstage::max_active){
            auto* child=stage_slot(q.id);
            auto* parent=stage_slot(q.stage_socket->parent);
            if(!child || !parent || parent->w14_has_socket)continue;
            const auto anchor=bone(*parent,q.stage_socket->bone);
            if(!anchor)continue;
            const auto root=transforms.getInstance(child->instance->instance->getRoot());
            if(!root)continue;
            auto bind=q.stage_socket->inherit_rotation ? *anchor :
                mat4f::translation(float3{(*anchor)[3].x,(*anchor)[3].y,(*anchor)[3].z});
            const mat4f world=bind*child->world;
            transforms.setTransform(root,world);
            child->world=world;
            ++accepted_sockets;
            bool in_view=true;
            if(cull_camera_){
                const auto c=world*float4{child->bound_center.x,child->bound_center.y,child->bound_center.z,1.f};
                const float scale=std::max({length(float3{world[0].x,world[0].y,world[0].z}),
                    length(float3{world[1].x,world[1].y,world[1].z}),
                    length(float3{world[2].x,world[2].y,world[2].z})});
                in_view=cull_camera_->getFrustum().intersects(float4{c.x,c.y,c.z,child->bound_radius*scale});
            }
            set_scene_model_visible(*child,in_view);
            scene_coverage_ |= child->instance->in_scene && child->instance->optical_coverage;
            if(verify_visuals_ && (q.tick%60==0 || !child->w14_report_socket)){
                child->w14_report_socket=true;
                std::cout<<"RUNNER_STAGE_SOCKET id="<<q.id<<" parent="<<q.stage_socket->parent
                         <<" bone="<<std::quoted(q.stage_socket->bone)<<" tick="<<q.tick
                         <<" xyz="<<world[3].x<<','<<world[3].y<<','<<world[3].z<<'\n';
            }
        }
        for(const auto& q:cues)if(!q.stage_links.empty()){
            auto* start=stage_slot(q.id);
            if(!start)continue;
            for(const auto& link:q.stage_links){
                namespace vf=waterengine::vfx;
                if(stage_link_cues_.size()>=vf::flow_max_active)break;
                const auto* end=stage_slot(link.other);
                if(!end)continue;
                const auto A=bone(*start,link.bone), B=bone(*end,link.other_bone);
                if(!A||!B || std::any_of(stage_link_cues_.begin(),stage_link_cues_.end(),
                    [&](const auto& prior){return prior.preset==link.preset;}))continue;
                std::array<waterengine::animation::Vec3,vf::flow_max_dynamic_points> buffer;
                const auto points=std::span(buffer).first(link.samples);
                if(!waterengine::animation::stage::make_rein({(*A)[3].x,(*A)[3].y,(*A)[3].z},
                        {(*B)[3].x,(*B)[3].y,(*B)[3].z},.01f*float(link.sag_cm),points))continue;
                vf::FlowRibbonCue draw;
                draw.preset=link.preset;draw.tick=q.tick;
                draw.points.reserve(link.samples);
                const auto cm=[](float v){return static_cast<int>(std::lround(v*100.f));};
                if(std::any_of(points.begin(),points.end(),[](const auto& p){
                    return std::abs(p.x)>1000.f || std::abs(p.y)>1000.f || std::abs(p.z)>1000.f;
                }))continue;
                for(const auto& p:points){
                    const vf::FlowPoint point{{cm(p.x),cm(p.y),cm(p.z)},int(link.width_cm),100};
                    if(draw.points.empty() || draw.points.back().cm!=point.cm)draw.points.push_back(point);
                }
                if(draw.points.size()<2)continue;
                if(verify_visuals_ && (q.tick%60==0 || !start->w14_report_link)){
                    std::cout<<"RUNNER_STAGE_LINK id="<<q.id<<" other="<<link.other
                             <<" preset="<<link.preset<<" tick="<<q.tick<<" points="<<draw.points.size()
                             <<" from="<<draw.points.front().cm[0]<<','<<draw.points.front().cm[1]<<','<<draw.points.front().cm[2]
                             <<" to="<<draw.points.back().cm[0]<<','<<draw.points.back().cm[1]<<','<<draw.points.back().cm[2]<<'\n';
                }
                stage_link_cues_.push_back(std::move(draw));
            }
            start->w14_report_link=true;
        }
        for (auto it=script_scene_models_.begin();it!=script_scene_models_.end();) {
            if (it->second.seen) { ++it; continue; }
            release_scene_model(it->second);
            it=script_scene_models_.erase(it);
        }
        if (region_changed && !active_region.empty()) {
            std::set<std::pair<uint32_t,bool>> referenced;
            for (const auto& [id,slot]:script_scene_models_)
                referenced.emplace(slot.role,bool(slot.pbr));
            for (auto it=scene_model_pools_.begin();it!=scene_model_pools_.end();) {
                const auto& region=it->second.def.region;
                if (!region.empty() && region!=active_region &&
                    !referenced.contains({it->first.first,it->first.second})) {
                    auto& pool=it->second;
                    if (pool.batch_renderer) { pool.batch_renderer->shutdown(); pool.batch_renderer.reset(); }
                    for (auto& rec:pool.instances) {
                        if (rec->in_scene && rec->instance) {
                            scene_.removeEntities(rec->instance->getEntities(),rec->instance->getEntityCount());
                            rec->in_scene=false;
                        }
                    }
                    pool.destroy_assets();
                    if(pool.world_packed)world_resident_bytes_-=pool.bytes.size();
                    it=scene_model_pools_.erase(it);
                } else ++it;
            }
        }
        if(verify_visuals_ && world_degraded && world_degraded!=world_reported_fallback_)
            std::cout<<"RUNNER_WORLD_FALLBACK_LIMIT skipped="<<world_degraded<<" step="<<presentation_step_<<'\n';
        world_reported_fallback_=world_degraded;
        sync_scene_model_batches();
        std::map<std::pair<uint32_t,bool>,size_t> loaded_per_pool;
        for (const auto& [id,slot]:script_scene_models_)
            ++loaded_per_pool[{slot.role,bool(slot.pbr)}];
        uint64_t resident_triangles=0,scene_triangles=0;
        for (const auto& [key,pool]:scene_model_pools_)
            if (pool.batchable && pool.batch_renderer) {
                const auto tris=desktop::scenebatch::PoolRenderer::asset_triangles(pool.batch_asset);
                resident_triangles+=tris;
                scene_triangles+=tris*loaded_per_pool[key];
            }
        bool budget_logged=false;
        if (verify_visuals_) {
            size_t visible=0, drawn=0, culled=0;
            for (const auto& [id,slot]:script_scene_models_) {
                if (!slot.visible) continue;
                ++visible;
                const bool is_drawn=slot.batch ? slot.drawn : (slot.instance && slot.instance->in_scene);
                if (is_drawn) ++drawn; else ++culled;
            }
            if (new_uploads || spawned || reported_scene_cues_!=cues.size() ||
                reported_scene_loaded_!=script_scene_models_.size() ||
                reported_scene_drawn_!=drawn || reported_scene_culled_!=culled ||
                reported_scene_region_culled_!=region_culled ||
                reported_scene_triangles_!=reported_triangles_ ||
                reported_resident_triangles_!=resident_triangles ||
                reported_scene_region_!=active_region) {
                reported_scene_cues_=cues.size(); reported_scene_loaded_=script_scene_models_.size();
                reported_scene_drawn_=drawn; reported_scene_culled_=culled;
                reported_scene_region_culled_=region_culled; reported_scene_region_=active_region;
                reported_scene_triangles_=reported_triangles_;
                reported_resident_triangles_=resident_triangles;
                size_t pool_bytes=0;
                for (const auto& [key,pool]:scene_model_pools_) pool_bytes+=pool.bytes.size();
                std::cout << "RUNNER_RENDER_BUDGET cues=" << cues.size()
                    << " loaded=" << script_scene_models_.size() << " visible=" << visible
                    << " new_uploads=" << new_uploads
                    << " renderables=" << engine_.getRenderableManager().getComponentCount()
                    << " transforms=" << engine_.getTransformManager().getComponentCount()
                    << " drawn=" << drawn << " culled=" << culled
                    << " upload_bytes=" << upload_bytes << " pools=" << scene_model_pools_.size()
                    << " pool_bytes=" << pool_bytes
                    << " gpu_instanced=" << (reported_batch_pools_ ? 1 : 0)
                    << " batches=" << reported_batch_batches_
                    << " lod0=" << reported_lod_[0] << " lod1=" << reported_lod_[1] << " lod2=" << reported_lod_[2]
                    << " region_culled=" << region_culled
                    << " visible_triangles=" << reported_triangles_
                    << " resident_triangles=" << resident_triangles
                    << " scene_triangles=" << scene_triangles
                    << '\n';
                budget_logged=true;
            }
        }
        if (verify_visuals_ && (new_uploads || spawned || budget_logged))
            std::cout << "RUNNER_SCENE_MODELS cues=" << cues.size()
            << " loaded=" << script_scene_models_.size() << " new=" << new_uploads
            << " spawned=" << spawned << " region_culled=" << region_culled << '\n';
    }

    void ambient_decoration() {
        const auto tick=preview_mode_ ? preview_tick_ : combat_tick_.value_or(presentation_step_-ambient_started_);
        for (size_t i=0;i<actors_.size();++i) {
            auto& actor=actors_[i];
            if (actor.emissive_pulses.empty() || actor.last_pulse_tick==tick) continue;
            actor.last_pulse_tick=tick;
            for (const auto& pulse:actor.emissive_pulses) {
                const float factor=toon_emissive_pulse_factor(pulse.depth,pulse.period,
                    static_cast<int>(tick%uint64_t(pulse.period)));
                pulse.target->setParameter("emissiveColor",pulse.base*factor);
            }
            if (verify_visuals_ && tick % 17 == 0)
                std::cout << "RUNNER_TOON_ACTOR_PULSE actor=" << i+1
                          << " tick=" << tick << " slots=" << actor.emissive_pulses.size() << '\n';
        }
        if (tick==ambient_sampled_tick_) return;
        ambient_sampled_tick_=tick;
        if (level_.animator && ambient_clip_>=0 && ambient_duration_>0.f) {
            level_.animator->applyAnimation(static_cast<size_t>(ambient_clip_),
                float(std::fmod(double(tick)/60.,double(ambient_duration_))));
            level_.animator->updateBoneMatrices();
        }
        float ambient=1.f;
        const bool temporal_environment=environment_ && environment_->day_cycle &&
            (!preview_mode_ || environment_->day_cycle->preview);
        if(day_frame_ && !temporal_environment){
            // Mode can switch without changing the level data pointer.
            day_frame_.reset();
            cycle_sky_running_=false;
            cycle_reported_rain_=false;
            weather_backdrop_.enable(false);celestial_backdrop_.enable(false);
            scene_lights_.disable_celestial();environment_fx_.cycle_sky(false);
            view_.setMaterialGlobal(1,{0.f,0.f,0.f,1.f});
            view_.setMaterialGlobal(2,{0.f,0.f,0.f,1.f});
            environment_fx_.restore_cycle_fog(environment_?environment_->distance_fog:std::nullopt);
            if(environment_){
                constexpr float deg=.01745329252f;
                const float a=environment_->key_yaw_degrees*deg,b=environment_->key_elevation_degrees*deg;
                const auto tint=environment_detail::linear_rgb(environment_->key_rgb);
                scene_lights_.solar({std::sin(a)*std::cos(b),std::sin(b),std::cos(a)*std::cos(b)},
                    {tint[0],tint[1],tint[2]},1.f);
            }
        }
        if (temporal_environment) {
            using namespace filament::math;
            const auto& day=*environment_->day_cycle;
            const auto sw=day.at(tick);
            const bool window_changed=!day_frame_ || day_frame_->segment!=sw.segment;
            day_frame_=sw;
            const auto& k=day_frame_->frame;
            constexpr float deg=.01745329252f;
            const float a=k.sun_yaw_degrees*deg,b=k.sun_elevation_degrees*deg;
            const float3 sun{std::sin(a)*std::cos(b),std::sin(b),std::cos(a)*std::cos(b)};
            const auto tint=filament::Color::cct(k.cct_kelvin);
            scene_lights_.solar(sun,tint,k.key_percent*.01f);
            ambient=k.ambient_percent*.01f;
            const bool changed_sky=!cycle_sky_running_;
            const auto* dome=environment_->panorama_cycle ? &*environment_->panorama_cycle : nullptr;
            const bool has_dome=dome && celestial_texture_ && celestial_backdrop_ready_;
            celestial_backdrop_.enable(has_dome);
            weather_backdrop_.enable(!has_dome);
            const bool sky_visible=has_dome ? celestial_backdrop_.enabled():weather_backdrop_.enabled();
            if(changed_sky && sky_visible) {
                environment_fx_.cycle_sky(true);
                cycle_sky_running_=true;
            }
            if(has_dome){
                const auto mu=waterengine::rendering::authored_sky::direction(
                    k.sun_yaw_degrees+dome->moon_yaw_offset_degrees,dome->moon_altitude_degrees);
                const float radius_s=dome->sun_radius_tenths*.1f*deg,radius_m=dome->moon_radius_tenths*.1f*deg;
                celestial_backdrop_.optics(celestial_texture_,{float(mu.x),float(mu.y),float(mu.z)},
                    (dome->reference_yaw_degrees-k.sun_yaw_degrees)*deg,dome->blend_percent*.01f,
                    {std::cos(radius_s),std::cos(radius_s*.79f),std::cos(radius_m),std::cos(radius_m*.84f)},
                    dome->sun_luminance_percent*.01f,dome->moon_luminance_percent*.01f);
                celestial_backdrop_.update(k,sun,tint,sw.tick,day.duration);
                scene_lights_.update_celestial(*environment_,sw.tick,verify_visuals_);
                if(verify_visuals_ && (window_changed || (tick%60u)==0))
                    std::cout<<"RUNNER_PANORAMA_SKY tick="<<sw.tick<<" phase="<<sw.segment<<" hdr=1"
                             <<" solar_yaw="<<k.sun_yaw_degrees<<" moon_yaw="<<k.sun_yaw_degrees+dome->moon_yaw_offset_degrees<<'\n';
            }else weather_backdrop_.update(k,sun,tint,sw.tick,day.duration);
            environment_fx_.cycle_fog(day.fog_start_cm,k.fog_density_per_m,k.fog);
            view_.setMaterialGlobal(1,float4{sun.x,sun.y,sun.z,2.f});
            view_.setMaterialGlobal(2,float4{tint.r*k.key_percent*.01f,tint.g*k.key_percent*.01f,
                tint.b*k.key_percent*.01f,k.wet_percent*.01f});
            weather_sampled_=false;
            if(verify_visuals_ && (window_changed || (tick%60u)==0)){
                std::cout<<"RUNNER_DAY_CYCLE tick="<<sw.tick<<" segment="<<sw.segment
                    <<" kelvin="<<k.cct_kelvin<<" sun="<<k.key_percent<<" ambient="<<k.ambient_percent
                    <<" lamps="<<k.lamps_percent<<" stars="<<k.stars_percent<<" rain="<<k.rain_percent
                    <<" wetness="<<k.wet_percent<<" ev="<<k.exposure_ev<<" sky="<<sky_visible<<'\n';
            }
        } else if(!preview_mode_ && environment_ && environment_->weather && environment_->distance_fog){
            const auto sample=waterengine::runner::scene_weather_sample(*environment_->weather,tick);
            weather_sample_=sample;
            weather_sampled_=true;
            const bool flashing=sample.flash>.005f;
            if(verify_visuals_ && (int(sample.index)!=weather_index_ || flashing!=weather_flashing_))
                std::cout<<"RUNNER_WEATHER phase="<<(sample.index+1)<<" tick="<<tick
                         <<" fog_end_cm="<<sample.fog_end_cm<<" ember_count="<<sample.ember_count
                         <<" flash="<<flashing<<" rain="<<sample.rain<<" wetness="<<sample.wetness<<'\n';
            weather_index_=int(sample.index);weather_flashing_=flashing;
            weather_embers_=sample.ember_count;
            float daylight=1.f;
            if (environment_->minute_of_day>=0)
                daylight=waterengine::runner::scene_daylight_sample(environment_->minute_of_day).daylight;
            ambient=sample.ambient*(1.f+sample.flash)*daylight*(1.f-0.2f*sample.rain)*(1.f-0.08f*sample.wetness);
            environment_fx_.weather(environment_->distance_fog->start_cm,sample);
        }
        scene_lights_.animate(float(tick%216000)/60.f,ambient,
            day_frame_?day_frame_->frame.lamps_percent*.01f:1.f);
    }
    void update_world_style(Camera& camera,bool permitted){
        style_front_.update(permitted?style_front_request_:nullptr,style_front_tick_);
        auto* tex=style_front_.texture();
        effects_.bind_style_field(tex);
        const auto eye=camera.getPosition();
        const bool old_sky=style_sky_active_;
        style_sky_active_=style_backdrop_.style(tex,{eye.x,eye.y,eye.z},style_front_.sky_reach());
        if(style_sky_active_){
            environment_fx_.cycle_sky(true);
            weather_backdrop_.enable(false);celestial_backdrop_.enable(false);
        }else if(old_sky){
            if(day_frame_){
                const bool dome=environment_&&environment_->panorama_cycle&&celestial_texture_&&celestial_backdrop_ready_;
                celestial_backdrop_.enable(dome);weather_backdrop_.enable(!dome);
                environment_fx_.cycle_sky((dome&&celestial_backdrop_.enabled())||(!dome&&weather_backdrop_.enabled()));
            }else environment_fx_.cycle_sky(false);
        }
        if(const auto* sample=style_front_.state();sample&&environment_&&environment_->distance_fog&&!day_frame_){
            const auto& fog=*environment_->distance_fog;
            const auto dir=camera.getForwardVector();const double z=.005*(double(fog.start_cm)+fog.end_cm);
            const auto w=world_style::at(*sample,{eye.x+dir.x*z,eye.y+dir.y*z,eye.z+dir.z*z},.5);
            std::array<float,3> color{};
            for(unsigned i=0;i<4;++i){
                const auto c=world_style::encode_color(sample->colors[i].haze_rgb);
                for(unsigned j=0;j<3;++j)color[j]+=c[j]*float(w.w[i]);
            }
            environment_fx_.cycle_fog(float(fog.start_cm),100.f/float(fog.end_cm-fog.start_cm),color);
            style_fog_active_=true;
        }else if(style_fog_active_){
            if(!day_frame_)environment_fx_.restore_cycle_fog(environment_?environment_->distance_fog:std::nullopt);
            style_fog_active_=false;
        }
    }
    void update_world_cards(Camera& camera,unsigned w,unsigned h,bool permitted){
        const auto* request=permitted?world_cards_request_:nullptr;
        if(!request&&!world_cards_)return;
        if(!world_cards_)world_cards_=std::make_unique<WorldCardRenderer>(engine_,scene_);
        world_cards_->update(request,camera,w,h,world_cards_tick_,style_front_.texture());
    }
    void update_cloud_sea(Camera& camera,bool permitted){
        const auto* request=permitted?cloud_sea_request_:nullptr;
        if(request&&request->layer.opacity<=0.0&&request->fog.empty())request=nullptr;
        if(!request&&!cloud_sea_)return;
        if(!cloud_sea_)cloud_sea_=std::make_unique<CloudSeaRenderer>(engine_,scene_);
        cloud_sea_->update(request,camera,cloud_sea_tick_,style_front_.texture());
    }
    void preview_camera(Camera& camera, int w, int h) {
        cull_camera_=&camera;
        if (cinema_sample_) {
            const auto& p=cinema_sample_->camera;
            double far_m=400.;
            const auto level=manifest_.levels.find(level_id_);
            if(level!=manifest_.levels.end()&&(level->second.world_cards||level->second.cloud_sea||level->second.style_front)&&level->second.show_timeline)
                far_m=level->second.show_timeline->world_far_m;
            using namespace filament::math;
            std::optional<double3> u;
            if(std::abs(p.roll_deg)>.0001f){
                const double3 pos{p.eye[0],p.eye[1],p.eye[2]};
                const double3 look{p.target[0],p.target[1],p.target[2]};
                const auto forward=normalize(look-pos);
                const auto r=normalize(cross(forward,std::abs(forward.y)>.99?double3{0,0,1}:double3{0,1,0}));
                const auto tilt=cross(r,forward);const auto k=double(p.roll_deg)*.0174532925199433;
                u=tilt*std::cos(k)+r*std::sin(k);
            }
            output_camera(camera,{p.eye[0],p.eye[1],p.eye[2]},
                {p.target[0],p.target[1],p.target[2]},p.fov_deg,double(w)/h,u,far_m>400.?0.6:.05,far_m);
            return;
        }
        if (first_person_) {
            const auto& fp=*first_person_;
            output_camera(camera,{fp.eye.x,fp.eye.y,fp.eye.z},
                {fp.target.x,fp.target.y,fp.target.z},double(fp.fov_deg),double(w)/h);
            return;
        }
        if (!preview_id_) {
            if (!streamed_preview_) {
                const auto map=manifest_.levels.find(level_id_);
                if (map!=manifest_.levels.end() && map->second.preview_camera) {
                    const auto& shot=*map->second.preview_camera;
                    const auto metres=[](const auto& v) {
                        return filament::math::double3{v[0]*.01,v[1]*.01,v[2]*.01};
                    };
                    output_camera(camera,metres(shot.eye_cm),metres(shot.target_cm),shot.fov_degrees,double(w)/h);
                    return;
                }
            }
            if (streamed_preview_) output_camera(camera,{-.4,2.22,5.5},{-.4,1.51,0},42,double(w)/h);
            else output_camera(camera,{-4.0,6.8,7.8},{-4.0,1.45,-4.2},56,double(w)/h);
            return;
        }
        const auto& opt=manifest_.characters.at(preview_id_).preview;
        const float unit = std::clamp(std::max(actors_[0].height / 3.15f, actors_[0].width / 4.4f),.55f,2.f);
        float aim = (actors_[0].width > actors_[0].height*1.4f ? -1.37f : -1.65f)*unit;
        const double aspect=double(w)/h;
        const float center_y = actors_[0].height*(opt ? opt->target_height_percent*.01f : .50f);
        const double fov=opt ? opt->fov_degrees : 42;
        const double distance=5.55*unit*(opt ? opt->distance_percent*.01 : 1.);
        if (opt && opt->screen_anchor_percent) {
            const auto offset=(opt->screen_anchor_percent.value()*.02-1)*distance*std::tan(fov*.00872664626)*aspect;
            aim=float(-offset);
        }
        output_camera(camera,{aim,center_y+.71f*unit,distance},{aim,center_y,0},fov,aspect);
    }

    bool local_seat_camera(const std::string& level) const {
        const auto map=manifest_.levels.find(level);
        // Desktop authored physical input belongs to the first ABI lane.
        // A camera observing the other seat is not that lane's input compass.
        return map!=manifest_.levels.end() && map->second.camera && map->second.camera->seat_follow &&
               (direct_seat_ || map->second.camera->seat_follow->seat==1);
    }

    void advance_seat_follow(const we_match_frame_v1& f,waterengine::runner::SeatFollowInput input,
                             const std::optional<we_match_visual_v1>& authority={}) {
        const auto& camera=manifest_.levels.at(level_id_).camera;
        if (!camera || !camera->seat_follow) return;
        auto spec=*camera->seat_follow;
        if (direct_seat_) spec.seat=direct_seat_;
        const auto root=runner_actor_anchor(f,spec.seat-1,spec.height);
        const auto other=spec.seat==1 ? 1u : 0u;
        const auto target=f.hp[other] ? std::optional{runner_actor_anchor(f,other,0)} : std::nullopt;
        if (spec.hold_manual_until_activity && authority && f.phase==WE_MATCH_FIGHTING) {
            switch (authority->pose[spec.seat-1]) {
                case WE_POSE_ATTACK: case WE_POSE_ATTACK_2: case WE_POSE_ATTACK_3:
                case WE_POSE_ATTACK_4:
                    input.local_melee=true;
                    [[fallthrough]];
                case WE_POSE_CAST: case WE_POSE_GUARD:
                    input.local_action=true;
                    break;
                default: break;
            }
        }
        seat_follow_.update(spec,root,target,input);
    }

    std::array<int8_t,2> camera_relative_axes(int8_t side,int8_t fore) const {
        const auto world=seat_follow_.world_move(side,fore);
        const double mag=std::hypot(world[0],world[1]);
        const double scale=mag>120. ? 120./mag : 1.;
        return {int8_t(std::lround(world[0]*scale)),int8_t(std::lround(world[1]*scale))};
    }

    void battle_camera(Camera& camera, const we_match_frame_v1& f, int w, int h,
                       RunnerScreenPlayers* projected,waterengine::script::UiFrame::ScaleMode scale_mode,
                       double render_alpha) {
        cull_camera_=&camera;
        using namespace filament::math;
        const float cx = (float(f.x[0]) + float(f.x[1])) / 12000.0f;
        const float cz = (float(f.z[0]) + float(f.z[1])) / 12000.0f;
        const float separation = std::hypot(float(f.x[0]) - float(f.x[1]), float(f.z[0]) - float(f.z[1])) / 6000.f;
        const auto& opt = manifest_.levels.at(level_id_).camera;
        double3 eye,focus;
        std::optional<double3> rig_up;
        double near_clip=.05, fov=52;
        std::array render_roots{runner_actor_anchor(f,0,0),runner_actor_anchor(f,1,0)};
        if (opt && opt->seat_follow) {
            auto spec=*opt->seat_follow;
            if (direct_seat_) spec.seat=direct_seat_;
            if (!seat_follow_.seeded()) advance_seat_follow(f,{});
            if (opt->interpolate_position) {
                for (size_t i=0;i<actors_.size();++i) {
                    const auto p=render_roots[i]=seat_render_track_.sample(i,world_frozen_?1.:render_alpha);
                    transform(actors_[i],{float(p.x),.02f+float(p.y),float(p.z)});
                    pose_attachment(i);
                }
            }
            const auto anchor=render_roots[spec.seat-1]+waterengine::runner::CameraPoint{0,spec.height,0};
            auto shot=seat_follow_.shot(spec,anchor);
            waterengine::runner::SeatSurfaceResult surface{};
            if (opt->follow_surface) surface=waterengine::runner::correct_seat_surface(*opt->follow_surface,anchor,shot);
            eye={shot.eye.x,shot.eye.y,shot.eye.z};
            focus=eye+double3{shot.direction.x,shot.direction.y,shot.direction.z};
            rig_up=double3{shot.up.x,shot.up.y,shot.up.z};
            fov=opt->fov_degrees;
            near_clip=spec.near_clip;
            if (verify_visuals_ && (!camera_seeded_ || f.tick!=logged_camera_tick_)) {
                std::cout << "RUNNER_SEAT_FOLLOW tick=" << f.tick << " seat=" << spec.seat
                    << " distance=" << shot.distance << " fov=" << fov << " yaw_input=" << shot.gameplay_yaw
                    << " yaw_view=" << shot.rendered_yaw << " pitch_view=" << shot.rendered_pitch
                    << " side=" << shot.render_side << " blend=" << shot.blend
                    << " observing=" << shot.observing << " render_alpha=" << render_alpha
                    << " anchor_x=" << anchor.x << " anchor_y=" << anchor.y << " anchor_z=" << anchor.z
                    << " ground_hit=" << surface.ground << " ceiling_hit=" << surface.ceiling << " surface_corrected=" << surface.moved
                    << " eye_x=" << eye.x << " eye_y=" << eye.y << " eye_z=" << eye.z << '\n';
                logged_camera_tick_=f.tick;
            }
        } else if (opt && opt->fit_actors) {
            const double aspect = double(w) / h;
            const auto previous_side = camera_side_;
            const double near_plus = f.max_z/6000. - opt->wall_margin_cm*.01;
            const double near_minus = f.min_z/6000. + opt->wall_margin_cm*.01;
            focus = {cx,opt->focus_height_cm*.01,cz};
            if (camera_seeded_) {
                const auto k = opt->follow_percent*.01;
                focus = camera_focus_ + (focus - camera_focus_) * k;
            }
            if (!camera_seeded_) camera_side_ = near_plus - focus.z >= focus.z - near_minus ? 1.f : -1.f;
            std::array<runner_framing::Envelope,2> envelopes;
            for (size_t i=0;i<envelopes.size();++i) {
                const auto& a = actors_[i];
                const double yaw = a.yaw + a.model_yaw;
                const double c = std::abs(std::cos(yaw)), si = std::abs(std::sin(yaw));
                const double pad = opt->extra_actor_radius_cm*.01;
                const bool broad = a.pose != WE_POSE_IDLE && a.pose != WE_POSE_WALK && a.pose != WE_POSE_GUARD;
                const double extra_height = broad ? opt->motion_headroom_cm*.01 : .08;
                const auto pos = double3{f.x[i]/6000.,a.elevation,f.z[i]/6000.};
                const auto bary = a.bounds.center()*a.scale;
                const double dx = std::cos(yaw)*bary.x + std::sin(yaw)*bary.z;
                const double dz = std::cos(yaw)*bary.z - std::sin(yaw)*bary.x;
                const double radius_x = a.radius_override > 0 ? a.radius_override : (c*a.width+si*a.depth)*.5;
                const double radius_z = a.radius_override > 0 ? a.radius_override : (si*a.width+c*a.depth)*.5;
                double3 lo{pos.x+dx-radius_x-pad, pos.y, pos.z+dz-radius_z-pad};
                double3 hi{pos.x+dx+radius_x+pad, pos.y+a.height+extra_height, pos.z+dz+radius_z+pad};
                if (attachments_[i].asset) {
                    const auto& tm = engine_.getTransformManager();
                    const auto matrix = tm.getWorldTransform(tm.getInstance(attachments_[i].asset->getRoot()));
                    const auto& box = attachments_[i].bounds;
                    for (float x : {box.min.x,box.max.x}) for (float y : {box.min.y,box.max.y})
                        for (float z : {box.min.z,box.max.z}) {
                            const auto p = matrix * float4{x,y,z,1};
                            lo = {std::min(lo.x,double(p.x)),std::min(lo.y,double(p.y)),std::min(lo.z,double(p.z))};
                            hi = {std::max(hi.x,double(p.x)),std::max(hi.y,double(p.y)),std::max(hi.z,double(p.z))};
                        }
                }
                auto center = (lo+hi)*.5; center.y=lo.y;
                envelopes[i] = {center,(hi.x-lo.x)*.5,(hi.z-lo.z)*.5,hi.y-lo.y};
            }
            runner_framing::Input input{focus,double(opt->fov_degrees),aspect,opt->minimum_distance_cm*.01,
                                        opt->maximum_distance_cm*.01,0,camera_side_,opt->rise_percent*.01,
                                        opt->horizontal_margin_percent*.01,opt->vertical_margin_percent*.01};
            const auto room_for = [&](float side) { return side>0 ? near_plus-focus.z : focus.z-near_minus; };
            input.room = room_for(camera_side_);
            auto shot = runner_framing::fit(input,envelopes);
            if (!shot.fits || shot.vertical_fov_degrees>opt->fov_degrees+8) {
                auto alt = input; alt.side = -camera_side_; alt.room = room_for(float(alt.side));
                const auto other = runner_framing::fit(alt,envelopes);
                if (other.fits && (!shot.fits || other.vertical_fov_degrees + 12 < shot.vertical_fov_degrees)) {
                    input = alt; shot = other; camera_side_ = float(alt.side);
                }
            }
            if (camera_seeded_ && camera_side_ == previous_side && shot.boom < camera_boom_) {
                const auto k = opt->follow_percent*.01;
                input.min_boom = std::max(input.min_boom,std::lerp(camera_boom_,shot.boom,k));
                shot = runner_framing::fit(input,envelopes);
            }
            eye = shot.eye;
            fov = shot.vertical_fov_degrees;
            camera_boom_ = shot.boom;
            if (verify_visuals_ && (!camera_seeded_ || (f.tick%30 == 0 && f.tick != logged_camera_tick_))) {
                std::cout << "RUNNER_CAMERA_FIT tick=" << f.tick << " boom=" << shot.boom << " fov=" << fov
                          << " side=" << camera_side_ << " fits=" << shot.fits << " separation=" << separation << '\n';
                logged_camera_tick_ = f.tick;
            }
        } else if (opt) {
            const float aspect = float(w) / float(h);
            fov = opt->fov_degrees;
            const float room_plus = float(f.max_z)/6000.f - cz - .65f;
            const float room_minus = cz - float(f.min_z)/6000.f - .65f;
            if (!camera_seeded_) camera_side_ = room_plus >= room_minus ? 1.f : -1.f;
            else if ((camera_side_ > 0 ? room_plus : room_minus) < 2.f &&
                     (camera_side_ > 0 ? room_minus : room_plus) > 4.f)
                camera_side_ = -camera_side_;
            const float angle = float(fov) * .00872664626f;
            const float fit = separation * .66f / (std::tan(angle)*aspect);
            const float distance = std::clamp(fit, opt->minimum_distance_cm * .01f, opt->maximum_distance_cm * .01f);
            const float room = camera_side_ > 0 ? room_plus : room_minus;
            const float dz = std::min(distance,std::max(1.25f,room));
            const float focus_y = opt->focus_height_cm * .01f;
            focus = {cx, focus_y, cz};
            eye = {cx, focus_y + distance * opt->rise_percent * .01f, cz + camera_side_ * dz};
            if (camera_seeded_) {
                const bool switched = (eye.z - focus.z) * (camera_eye_.z - camera_focus_.z) < 0;
                if (!switched) {
                    eye = camera_eye_ + (eye - camera_eye_) * .20;
                    focus = camera_focus_ + (focus - camera_focus_) * .22;
                }
            }
        } else {
            const float radius = std::max(4.f,separation / 1.5f);
            eye = {cx, radius * 1.7f, cz + radius * 1.45f};
            focus = {cx,.75,cz};
        }
        camera_seeded_ = true;
        camera_eye_ = eye;
        camera_focus_ = focus;
        if (effects_.initialized()) {
            const uint32_t recent = std::max(actors_[0].fx_hit,actors_[1].fx_hit);
            if (recent > f.tick) {
                const double amt = double(recent-f.tick) * .005;
                eye.x += std::sin(f.tick*2.3) * amt;
                eye.y += std::cos(f.tick*1.7) * amt * .5;
            }
        }
        output_camera(camera,eye,focus,fov,double(w)/h,rig_up,near_clip);
        if (opt && opt->occlusion && opt->occlusion->enabled && opt->seat_follow &&
            (direct_seat_ || opt->seat_follow->seat==1)) {
            const auto view_proj=camera.getProjectionMatrix()*camera.getViewMatrix();
            const auto root=render_roots[direct_seat_ ? direct_seat_-1 : 0]; // the trusted local input lane
            unsigned visible_probes=0;
            for (size_t i=0;i<opt->occlusion->heights_cm.size();++i) {
                const auto aim=view_proj*double4{root.x,root.y+opt->occlusion->heights_cm[i]*.01,root.z,1};
                if (aim.w>near_clip && std::abs(aim.x)<=aim.w && std::abs(aim.y)<=aim.w)
                    visible_probes|=1u<<i;
            }
            camera_occlusion_.update({eye.x,eye.y,eye.z},root,visible_probes,presentation_step_,verify_visuals_);
        }
        if (projected) {
            const auto view_proj = camera.getProjectionMatrix() * camera.getViewMatrix();
            for (size_t i=0;i<actors_.size();++i) {
                const auto p=render_roots[i];
                const auto& actor=actors_[i];
                const auto map_clip=[&](double4 clip) {
                    return HudOverlay::screenToAuthoredUi(w,h,
                        float((std::clamp(clip.x/clip.w,-8.,8.)*.5+.5)*w),
                        float((.5-std::clamp(clip.y/clip.w,-8.,8.)*.5)*h),scale_mode);
                };
                const auto clip = view_proj * double4{p.x,p.y+actor.height+.20,p.z,1};
                if (clip.w > .01) {
                    const auto xy=map_clip(clip);
                    projected->head[i]=waterengine::script::RunnerHudPoint{xy[0],xy[1]};
                    projected->head_visible_depth[i]=clip.w > near_clip;
                    if (std::abs(clip.x)<=clip.w && std::abs(clip.y)<=clip.w) {
                        projected->legacy[i*2]=xy[0]; projected->legacy[i*2+1]=xy[1];
                    }
                }
                // Project a conservative body volume independently of the head.
                // The caller decides how to avoid it and where to clamp its HUD.
                const double radius=std::clamp(.25*std::max(actor.width,actor.depth),.24,.75);
                for (unsigned corner=0; corner<8; ++corner) {
                    const auto c=view_proj*double4{p.x+(corner&1 ? radius : -radius),
                        p.y+(corner&2 ? actor.height : .04),p.z+(corner&4 ? radius : -radius),1};
                    if (c.w<=.01) continue;
                    const auto xy=map_clip(c);
                    auto& body=projected->body[i];
                    if (!body) body=waterengine::script::RunnerHudBox{xy[0],xy[1],xy[0],xy[1]};
                    body->left=std::min(body->left,xy[0]); body->top=std::min(body->top,xy[1]);
                    body->right=std::max(body->right,xy[0]); body->bottom=std::max(body->bottom,xy[1]);
                }
            }
        }
    }

    void apply_fabric(const std::vector<waterengine::script::MaterialFabric>& requests) {
        if ((preview_mode_ && streamed_preview_ && preview_id_!=desired_preview_) || requests==fabric_) return;
        const auto find=[&](const auto& needle,const auto& in) {
            return std::find_if(in.begin(),in.end(),[&](const auto& item) {
                return item.seat==needle.seat && item.slot==needle.slot;
            });
        };
        for (const auto& previous:fabric_) if (find(previous,requests)==requests.end()) {
            auto* asset=actors_[previous.seat-1].asset;
            if (asset) applyFabricSlot(*asset->getInstance(),previous.slot,nullptr);
        }
        for (const auto& a:requests) {
            const auto prior=find(a,fabric_);
            if (prior!=fabric_.end() && *prior==a) continue;
            auto* asset=actors_[a.seat-1].asset;
            if (!asset) continue;
            FabricAppearance spec{a.optical_depth,a.edge,a.sheen,a.roughness,a.cap,a.min_nv,
                                  a.lining_rgb,a.mask_from_base_alpha,a.alpha_scale};
            const auto result=applyFabricSlot(*asset->getInstance(),a.slot,&spec);
            if (result==ToonSlotResult::applied) {
                if (verify_visuals_) std::cout << "RUNNER_FABRIC seat=" << a.seat << " slot=" << std::quoted(a.slot)
                    << " depth=" << a.optical_depth << " cap=" << a.cap << '\n';
            } else if (reported_missing_.insert("fabric:"+std::to_string(a.seat)+":"+a.slot).second) {
                std::cerr << "RUNNER_FABRIC_UNBOUND seat=" << a.seat << " slot=" << std::quoted(a.slot)
                    << " result=" << int(result) << '\n';
            }
        }
        fabric_=requests;
    }

    void consume_presentation(waterengine::script::LuaHost& lua,bool active,bool new_battle_step) {
        ++presentation_step_;
        const bool preview = !active && preview_mode_;
        if (active || preview) active_flow_cues_ = lua.ui_frame().flow_ribbons;
        else active_flow_cues_.clear();
        if(preview)for(const auto& cue:stage_link_cues_){
            if(active_flow_cues_.size()>=waterengine::vfx::flow_max_active)break;
            if(std::none_of(active_flow_cues_.begin(),active_flow_cues_.end(),
                  [&](const auto& prior){return prior.preset==cue.preset;})) active_flow_cues_.push_back(cue);
        }
        flow_ribbons_.draw(active_flow_cues_,active||preview);
        text_cards_.sync(lua.ui_frame().text_cards, lua.text_textures(), active || preview);
        if (verify_visuals_ &&
            (text_cards_.activeCount() != reported_text_cards_active_ ||
             text_cards_.textureCount() != reported_text_cards_textures_ ||
             text_cards_.uploadCount() != reported_text_cards_uploads_ ||
             text_cards_.updateCount() != reported_text_cards_updates_)) {
            reported_text_cards_active_ = text_cards_.activeCount();
            reported_text_cards_textures_ = text_cards_.textureCount();
            reported_text_cards_uploads_ = text_cards_.uploadCount();
            reported_text_cards_updates_ = text_cards_.updateCount();
            std::cout << "RUNNER_TEXT_CARDS cues=" << lua.ui_frame().text_cards.size()
                      << " visible=" << text_cards_.activeCount()
                      << " gpu_textures=" << text_cards_.textureCount()
                      << " uploads=" << text_cards_.uploadCount()
                      << " updates=" << text_cards_.updateCount() << '\n';
        }
        preview_fx_ = {};
        const auto clock = preview ? preview_tick_ : combat_tick_.value_or(presentation_step_);
        const auto& cue = lua.camera_cue();
        if (cue.active && (active || preview)) {
            if (!director_ || !(director_->data == cue) || director_fraction(*director_) < 0) {
                director_ = DirectorCue{cue,presentation_step_};
                if (verify_visuals_) std::cout << "RUNNER_CAMERA_CUE step=" << presentation_step_
                                               << " authored=" << bool(cue.options) << '\n';
            }
        }
        lua.clear_camera_cue();
        if (active || preview) {
            const auto overlay = lua.camera_overlay();
            if (overlay.active) {
                if (!(camera_overlay_ == overlay) || overlay_age_ms() > 5000) {
                    camera_overlay_ = overlay;
                    camera_overlay_start_ = presentation_step_;
                    if (verify_visuals_) std::cout << "RUNNER_CAMERA_OVERLAY step=" << presentation_step_
                        << " shake=" << overlay.shake_intensity << " shake_ms=" << overlay.shake_ms
                        << " fov_delta=" << overlay.fov_delta_deg << " fov_ms=" << overlay.fov_ms << '\n';
                }
            }
            apply_screen_fx(lua.screen_fx());
        }
        lua.clear_camera_overlay();
        lua.clear_screen_fx();
        if (preview) {
            preview_fx_.requested = lua.vfx_spawns().size();
            if (lua.ui_frame().preview_paused) preview_fx_.paused = preview_fx_.requested;
        }
        if ((active && new_battle_step) || (preview && !lua.ui_frame().preview_paused))
            for (const auto& c : lua.vfx_spawns()) {
                if (!std::isfinite(c.x) || !std::isfinite(c.y) || !std::isfinite(c.z) || !std::isfinite(c.yaw) ||
                    std::max({std::abs(c.x),std::abs(c.y),std::abs(c.z)}) > 5000.f) {
                    if (preview) ++preview_fx_.invalid;
                    continue;
                }
                const auto at = manifest_.effects.find(c.vfx_id);
                if (at == manifest_.effects.end()) {
                    if (preview) ++preview_fx_.missing;
                    if (reported_missing_.insert("vfx:"+c.vfx_id).second)
                        std::cerr << "RUNNER_VFX_MISSING id=" << c.vfx_id << '\n';
                    continue;
                }
                if (!enqueue_effect(at->second,{c.x,c.y,c.z},c.yaw,clock)) {
                    if (preview) ++preview_fx_.overflow;
                    continue;
                }
                if (preview) ++preview_fx_.accepted;
                if (verify_visuals_) std::cout << "RUNNER_VFX_CUE id=" << c.vfx_id << " step=" << presentation_step_ << '\n';
            }
        lua.clear_vfx_spawns();
    }

    // Run only between beginFrame and endFrame, after feedback sampled every
    // authoritative socket. Restore immediately after submission: tentative
    // bones never leak back into gameplay, FX, attachment queries or Lua.
    bool paint_direct_startup(const VisualSelection& sel,const we_match_frame_v1& confirmed,uint64_t now) {
        if (world_frozen_ || !sel.direct_startup || !sel.pose || !sel.active || confirmed.phase!=WE_MATCH_FIGHTING ||
            now<sel.direct_startup_observed_us) return false;
        const auto& v=*sel.direct_startup;
        if (v.local_seat!=sel.direct_seat || v.local_seat<1 || v.local_seat>2 || v.round!=confirmed.round ||
            now-sel.direct_startup_observed_us+v.elapsed_us>=450000) return false;
        const size_t seat=v.local_seat-1;
        if (sel.pose->pose[seat]!=WE_POSE_IDLE && sel.pose->pose[seat]!=WE_POSE_CHARGE) return false;
        auto& a=actors_[seat];
        if (!a.animator || a.clip<0 || a.cue_until>confirmed.tick) return false;
        int clip=a.clips[v.pose];
        if (const auto it=a.skill_clips.find(v.skill_slot);it!=a.skill_clips.end()) clip=it->second;
        if (clip<0) return false;
        a.animator->applyAnimation(size_t(clip),sample(a.rules[v.pose],a.animator->getAnimationDuration(size_t(clip)),float(v.sample_tick)/60.f));
        spring_update(a,1.f/60.f);
        a.animator->updateBoneMatrices();
        pose_attachment(seat);
        return true;
    }
    void restore_direct_startup(uint32_t local_seat) {
        const size_t i=local_seat-1;
        auto& a=actors_[i];
        a.animator->applyAnimation(size_t(a.clip),a.confirmed_anim_time);
        if (a.confirmed_fade_alpha>=0 && a.previous_clip>=0)
            a.animator->applyCrossFade(size_t(a.previous_clip),a.confirmed_fade_time,a.confirmed_fade_alpha);
        spring_update(a,1.f/60.f);
        a.animator->updateBoneMatrices();
        pose_attachment(i);
    }
    bool preview_active() const noexcept { return preview_mode_; }
    std::optional<uint32_t> preview_visible_fighter() const noexcept {
        return preview_mode_ && preview_id_ && !preview_hidden_ ? std::optional{preview_id_} : std::nullopt;
    }
    float preview_standin_opacity() const noexcept {
        if (!staged_preview_) return 0.f;
        if (!preview_id_ || preview_hidden_) return 1.f;
        if (!preview_reveal_ns_) return 0.f;
        return 1.f-std::clamp(float(SDL_GetTicksNS()-preview_reveal_ns_)/120'000'000.f,0.f,1.f);
    }
    std::optional<uint32_t> preview_failed_fighter() const noexcept {
        return preview_mode_ && failed_preview_ ? std::optional{failed_preview_} : std::nullopt;
    }
    void profile_preview(bool value) noexcept { profile_preview_=value; }

    // W5 first slice: deterministic world-space ambient particles rendered through
    // the shared Vfx billboard pool (preview + battle). Four strata (falling
    // leaves, petals, far motes, surface skimmers) are pure functions of tick,
    // index and world position; wind drifts them, water clamps and floats them.
    template<size_t N>
    void append_ambient_particles(std::array<waterengine::vfx::VfxDrawItem,N>& items,
            size_t& n,float cx,float cz,uint64_t tick) {
        namespace vf = waterengine::vfx;
        if (!environment_ || !environment_->effects) return;
        const auto& ap=environment_->effects->ambient_particles;
        if (!ap.enabled || ap.density_percent<=0) return;
        if(!ap.regions.empty()){
            std::array<vf::PetalWater,waterengine::runner::scene_water_max_surfaces> water{};
            size_t count=0;
            const auto add_water=[&](const waterengine::runner::SceneWater& w){
                if(count<water.size())water[count++]={w.center_x_cm*.01f,w.center_z_cm*.01f,
                    w.size_cm*.005f,w.size_cm*.005f,w.level_cm*.01f};
            };
            if(environment_->water)add_water(*environment_->water);
            for(const auto& w:environment_->additional_waters)add_water(w);
            vf::PetalWind wind;
            if(const auto& w=environment_->effects->wind;w.enabled){
                const float yaw=w.direction_yaw_deg*.01745329252f;
                wind.dx=std::sin(yaw);wind.dz=std::cos(yaw);
                wind.speed=.37f+w.amplitude_cm*.022f;
                wind.gust=w.gust_percent*.01f;wind.frequency=w.frequency_percent*.01f;
            }
            wind.speed*=ap.wind_follow_percent*.01f;
            const auto c=rgb(uint32_t(ap.color_rgb));
            const unsigned cap=vf::ambient_slots_per_region(ap.quality);
            std::array<unsigned,5> stages{};
            std::array<unsigned,3> layer_count{};
            for(const auto& region:ap.regions){
                for(unsigned i=0;i<cap&&n<items.size();++i){
                    const unsigned density=unsigned(ap.density_percent)*region.shape.density_percent/100;
                    if(!vf::petal_selected(region.shape.seed,i,density))continue;
                    const auto v=vf::sample_canopy_petal(region.shape,wind,{water.data(),count},i,
                        tick,ap.fall_speed_percent*.01f,cx,cz);
                    if(v.alpha<.01f)continue;
                    const float ds=(cx-v.x)*(cx-v.x)+(cz-v.z)*(cz-v.z);
                    const unsigned layer=ds<16.f?0u:ds<81.f?1u:2u;
                    if(!vf::petal_selected(region.shape.seed^0xe1701a1u,i,ap.distance_density_percent[layer]))continue;
                    ++stages[static_cast<size_t>(v.stage)];
                    ++layer_count[layer];
                    const bool rest=v.stage==vf::PetalStage::grounded||v.stage==vf::PetalStage::floating;
                    const bool mote=v.stage==vf::PetalStage::suspended;
                    auto& d=items[n++];
                    d.primitive=rest?vf::PrimitiveKind::Mesh:vf::PrimitiveKind::Billboard;
                    d.shape=vf::MeshShape::Quad;
                    d.blend=vf::BlendMode::Alpha;
                    d.falloff=mote?vf::FalloffMode::Radial:vf::FalloffMode::Ribbon;
                    d.position={v.x,v.y,v.z};
                    const float size=v.size*.132f*ap.size_percent*.01f;
                    const float flutter=rest?1.f:.84f+.16f*std::sin(v.roll*3.83f);
                    d.scale={size*(rest?1.32f:1.12f),size*flutter*.71f,1.f};
                    if(rest){
                        d.euler_rad.x=-1.57079633f;
                        d.euler_rad.y=v.roll;
                    }else d.euler_rad.z=v.roll;
                    d.color={c.x,c.y,c.z,v.alpha};
                    const float glow=mote?.32f:.10f;
                    d.emissive={c.x*glow,c.y*glow,c.z*glow};
                    d.main_view_only=!ap.reflect_in_water;
                }
            }
            if(verify_visuals_&&(tick==30u||tick==60u||tick==150u||tick==300u||tick==600u)){
                std::cout<<"RUNNER_AMBIENT_PETALS tick="<<tick<<" regions="<<ap.regions.size()
                    <<" budget="<<cap*ap.regions.size()<<" canopy="<<stages[1]<<" haze="<<stages[2]
                    <<" grounded="<<stages[3]<<" floating="<<stages[4]<<" layers="
                    <<layer_count[0]<<','<<layer_count[1]<<','<<layer_count[2]
                    <<" in_reflection="<<ap.reflect_in_water<<'\n';
            }
            return;
        }
        const int count=std::clamp(int(std::lround(96.f*float(ap.density_percent)/100.f)),1,96);
        const float t=float(tick%216000)/60.f;
        const auto c=rgb(uint32_t(ap.color_rgb));
        float wdx=0.70710678f, wdz=0.70710678f, wamp=0.f;
        if (const auto& w=environment_->effects->wind; w.enabled) {
            const float yaw=float(w.direction_yaw_deg)*0.01745329252f;
            wdx=std::sin(yaw); wdz=std::cos(yaw);
            wamp=float(w.amplitude_cm)*.01f;
        }
        const float follow=float(ap.wind_follow_percent)*.01f*(0.35f+wamp*0.9f);
        const float fall_scale=float(ap.fall_speed_percent)*.01f;
        const float size_scale=float(ap.size_percent)*.01f;
        const bool has_water=environment_->water.has_value();
        const float wl=has_water?float(environment_->water->level_cm)*.01f:0.f;
        const float wcx=has_water?float(environment_->water->center_x_cm)*.01f:0.f;
        const float wcz=has_water?float(environment_->water->center_z_cm)*.01f:0.f;
        const float wsize=has_water?float(environment_->water->size_cm)*.005f:0.f;
        constexpr float span=16.f;
        auto wrap=[&](float v,float c0) {
            float d=std::fmod(v-c0,span); if(d<0.f)d+=span; return c0+d-span*.5f;
        };
        for (int i=0;i<count && n<items.size();++i) {
            const float fi=float(i);
            const float seed=std::fmod(fi*0.61803399f,1.f);
            const float seed2=std::fmod(fi*0.75487766f,1.f);
            const int layer=i&3;
            float fall=0.85f, size=0.13f, alpha=0.78f, drift=0.65f, spin=1.4f,
                  sx=1.25f, sy=0.72f;
            vf::FalloffMode mode=vf::FalloffMode::Ribbon;
            if (layer==1) { fall=0.48f; size=0.085f; alpha=0.62f; drift=1.0f; spin=2.1f; sx=1.1f; sy=0.8f; }
            else if (layer==2) { fall=0.20f; size=0.045f; alpha=0.46f; drift=0.35f; spin=0.7f; sx=1.f; sy=1.f; mode=vf::FalloffMode::Radial; }
            else if (layer==3) { fall=0.f; size=0.16f; alpha=0.48f; drift=1.25f; spin=0.8f; sx=1.3f; sy=0.9f; mode=vf::FalloffMode::Radial; }
            fall*=fall_scale;
            size*=size_scale*(0.75f+0.5f*seed2);
            float x=wrap(cx+(seed-.5f)*span+wdx*t*fall_scale*follow*drift,cx);
            float z=wrap(cz+(seed2-.5f)*span+wdz*t*fall_scale*follow*drift,cz);
            x=wrap(x+std::sin(t*.5f+seed*19.f)*.6f*drift,cx);
            z=wrap(z+std::cos(t*.4f+seed2*17.f)*.6f*drift,cz);
            float y=0.25f+4.8f*seed2;
            bool on_water=false;
            if (layer==3) {
                y=has_water?wl+.05f:0.22f+0.4f*seed2;
            } else {
                const float phase=std::fmod(t*fall*(0.75f+0.5f*seed)+seed*7.3f,1.f);
                y=5.1f-phase*4.9f;
                if (has_water && y<=wl+.05f && std::abs(x-wcx)<=wsize &&
                        std::abs(z-wcz)<=wsize) {
                    y=wl+.05f; on_water=true;
                    x+=std::sin(t*.5f+seed*11.f)*.25f;
                    z+=std::cos(t*.4f+seed2*13.f)*.25f;
                }
                alpha*=std::clamp((5.2f-y)/.55f,0.f,1.f);
            }
            if (!on_water && layer!=3) alpha*=std::clamp((y-.1f)/.45f,0.f,1.f);
            if (alpha<=0.01f) continue;
            auto& d=items[n++];
            d.primitive=vf::PrimitiveKind::Billboard;
            d.blend=vf::BlendMode::Alpha;
            d.falloff=mode;
            const float flutter=1.f+.28f*std::sin(t*2.3f+seed*31.f);
            d.position={x,y,z};
            d.scale={size*sx,size*sy*flutter,1.f};
            d.euler_rad.z=t*spin+seed*6.2831853f;
            d.color={c.x,c.y,c.z,alpha};
            const float glow=layer==2?.35f:.06f;
            d.emissive={c.x*glow,c.y*glow,c.z*glow};
        }
    }
    template<std::size_t N>
    void append_cycle_rain(std::array<waterengine::vfx::VfxDrawItem,N>& items,
                           size_t& n,float cx,float cz) {
        if(!day_frame_ || !environment_ || !environment_->day_cycle)return;
        namespace vf=waterengine::vfx;
        using namespace waterengine::runner;
        const auto& cycle=*environment_->day_cycle;
        const auto& t=*day_frame_;
        const auto strength=t.frame.rain_percent*.01f;
        if(strength<=.005f)return;
        const auto c=rgb(cycle.rain_rgb);
        int rain=0,curtains=0,ripples=0;
        const auto drops=unsigned(std::lround(strength*cycle.rain_streaks));
        for(unsigned i=0;i<drops && n<items.size();++i){
            const auto p=atmosphere::raindrop(i,t.tick,cx,cz,cycle.rain_radius_m,
                                              cycle.rain_floor_m,cycle.rain_height_m);
            auto& d=items[n++];++rain;
            d.primitive=vf::PrimitiveKind::Billboard;d.blend=vf::BlendMode::Alpha;
            d.falloff=vf::FalloffMode::Ribbon;
            d.position={p.x,p.y,p.z};d.scale={.010f+i%5u*.002f,.54f+i%7u*.042f,1.f};
            d.euler_rad.z=-.15f;d.soft_depth_m=cycle.soft_depth_m;
            const float tail=std::sin(p.age*3.14159265f);
            const float range=std::hypot(p.x-float(presented_eye_.x),p.z-float(presented_eye_.z));
            const float close=std::clamp((range-.25f)/1.0f,0.f,1.f);
            d.color={c.x,c.y,c.z,.30f*tail*close*(.65f+.35f*strength)};
            d.emissive={c.x*.16f,c.y*.16f,c.z*.16f};
            d.main_view_only=true;
        }
        const auto sheets=unsigned(std::lround(strength*cycle.rain_curtains));
        for(unsigned i=0;i<sheets && n<items.size();++i){
            auto& d=items[n++];++curtains;
            const float ang=float(i)*2.399963f;
            d.primitive=vf::PrimitiveKind::Billboard;d.blend=vf::BlendMode::Alpha;
            d.falloff=vf::FalloffMode::Radial;
            d.position={cx+std::cos(ang)*cycle.rain_radius_m*.71f,
                        cycle.rain_floor_m+cycle.rain_height_m*.40f,
                        cz+std::sin(ang)*cycle.rain_radius_m*.71f};
            d.scale={5.6f,cycle.rain_height_m*.89f,1.f};d.soft_depth_m=cycle.soft_depth_m*3.3f;
            d.color={c.x,c.y,c.z,.09f*strength};d.main_view_only=true;
        }
        if(environment_->water){
            // Use the true highest authored surface at each sample. Rain is
            // a visual overlay and cannot mutate the water or match simulation.
            const auto rings=unsigned(std::lround(strength*cycle.rain_ripples));
            for(unsigned i=0;i<rings && n<items.size();++i){
                const auto& w=*environment_->water;
                const auto p=atmosphere::raindrop(i+137u,t.tick,w.center_x_cm*.01f,w.center_z_cm*.01f,
                                                 w.size_cm*.0039f,0.f,1.f);
                const SceneWater* top=nullptr;
                const auto check=[&](const SceneWater& surf){
                    if(scene_water_contains(surf,p.x,p.z) && (!top || surf.level_cm>top->level_cm))top=&surf;
                };
                check(w);for(const auto& surf:environment_->additional_waters)check(surf);
                if(!top)continue;
                auto& d=items[n++];++ripples;
                d.primitive=vf::PrimitiveKind::Mesh;d.shape=vf::MeshShape::Ring;
                d.blend=vf::BlendMode::Alpha;d.falloff=vf::FalloffMode::RingBand;
                d.position={p.x,top->level_cm*.01f+.018f,p.z};
                const float radius=.07f+.39f*p.age;
                d.scale={radius,1.f,radius};
                d.color={.51f,.74f,.81f,.42f*(1.f-p.age)*strength};
                d.main_view_only=true;
            }
        }
        if(verify_visuals_ && (!cycle_reported_rain_ || (t.tick%60u)==0)){
            std::cout<<"RUNNER_DAY_RAIN tick="<<t.tick<<" streaks="<<rain<<" curtains="<<curtains
                     <<" ripples="<<ripples<<" depth_intersection="<<(rain+curtains>0 && cycle.soft_depth_m>0.f)<<'\n';
            cycle_reported_rain_=true;
        }
    }
    void sync_footstep_plant_inputs(const waterengine::runner::ShowFootsteps* spec) {
        namespace steps=waterengine::vfx::footsteps;
        footstep_profile_=(spec && spec->enabled && cinema_sample_)?spec:nullptr;
        footstep_press_={};
        footstep_grass_count_=0;
        if(!footstep_profile_ || !footstep_profile_->trample)return;
        std::array<steps::Mark,steps::max_tramples> past{};
        footstep_grass_count_=steps::marks_at(footstep_profile_->events,cinema_sample_->tick,true,past);
        for(size_t i=0;i<footstep_grass_count_;++i) {
            const auto& p=past[i];
            footstep_press_[i]={float(p.event.cm[0])*.01f,float(p.event.cm[2])*.01f,
                              p.amount,float(p.event.yaw_deg)*.01745329252f};
        }
    }
    void sync_footstep_visible() {
        namespace steps=waterengine::vfx::footsteps;
        if(!footstep_profile_ || !cinema_sample_){footstep_draw_.hide();return;}
        const auto& s=*footstep_profile_;
        const uint32_t tick=cinema_sample_->tick;
        std::array<int,2> wind{};
        if(environment_ && environment_->effects && environment_->effects->wind.enabled){
            const auto& w=environment_->effects->wind;
            const auto angle=float(w.direction_yaw_deg)*.01745329252f;
            const float speed=(37.f+float(w.amplitude_cm)*2.2f)*float(s.wind_follow_percent)*.01f;
            wind={int(std::lround(std::sin(angle)*speed)),int(std::lround(std::cos(angle)*speed))};
        }
        size_t n=0,m=0;
        if(s.dust)n=steps::dust_at(s.events,tick,wind,std::span(footstep_particles_).first(
             steps::max_dust*s.quality_percent/100));
        const auto eye=filament::math::float3{float(presented_eye_.x),float(presented_eye_.y),float(presented_eye_.z)};
        footstep_draw_.sync_dust(std::span(footstep_particles_).first(n),eye,s.dust_rgb);
        std::array<steps::Mark,steps::max_stamps> stamp{};
        if(s.stamps)m=steps::marks_at(s.events,tick,false,stamp);
        footstep_draw_.sync_stamps(std::span(stamp).first(m),s.stamp_rgb);
        if(verify_visuals_ && (tick%30==0 || !footstep_reported_)){
            footstep_reported_=true;
            std::cout<<"RUNNER_FOOTSTEP_FX tick="<<tick<<" dust="<<footstep_draw_.dust_count()
                     <<" grass="<<footstep_grass_count_<<" stamps="<<footstep_draw_.stamp_count()
                     <<" dust_requested="<<n<<" stamps_requested="<<m<<'\n';
        }
    }
    void preview_feedback() {
        sync_footstep_visible();
        if (!effects_.initialized()) return;
        std::array<waterengine::vfx::VfxDrawItem,32 + 96 + 108> items{};
        size_t n = 0;
        unsigned spray_count=0;
        fx_lights_pending_={};
        visit_effects(preview_tick_, [&](const ScriptEffect& effect,float age) {
            append_effect(items,n,spray_count,effect,age);
            add_effect_light(effect,age,1.f,false);
        });
        unsigned authored_active=0;
        if (vfx_timeline_) for(size_t i=0;i<vfx_timeline_->count;++i) {
            const auto& cue=vfx_timeline_->cues[i];
            const auto found=manifest_.effects.find(cue.effect);
            if(found==manifest_.effects.end()) {
                if(verify_visuals_ && reported_missing_.insert("vfx_track:"+cue.effect).second)
                    std::cerr << "RUNNER_VFX_TRACK_MISSING id=" << cue.effect << '\n';
                continue;
            }
            const auto& def=found->second;
            const auto age=waterengine::vfx::effect_age_ticks(vfx_timeline_->tick,cue.at,def.life_ticks);
            if(!age || cue.gain<=0.f)continue;
            const float frac=float(*age)/def.life_ticks;
            const ScriptEffect effect{cue.position,&def,cue.at,cue.yaw_deg*.01745329252f};
            const size_t first=n;
            append_effect(items,n,spray_count,effect,frac);
            const bool reduced=vfx_timeline_->reduced_flash;
            const float gain=cue.gain*(reduced?.65f:1.f);
            for(size_t j=first;j<n;++j) {
                items[j].color.a*=std::min(gain,1.f);
                items[j].emissive.x*=gain;
                items[j].emissive.y*=gain;
                items[j].emissive.z*=gain;
            }
            add_effect_light(effect,frac,cue.gain,reduced);
            ++authored_active;
        }
        sync_effect_lights();
        append_ambient_particles(items,n,float(presented_eye_.x),float(presented_eye_.z),preview_tick_);
        append_cycle_rain(items,n,float(presented_eye_.x),float(presented_eye_.z)-2.2f);
        if(verify_visuals_ && vfx_timeline_) std::cout << "RUNNER_VFX_TRACK tick=" << vfx_timeline_->tick
            << " epoch=" << preview_epoch_ << " active=" << authored_active
            << " lights=" << fx_lights_pending_.count << " reduced=" << vfx_timeline_->reduced_flash << '\n';
        preview_fx_.active=n;
        preview_fx_.draw=effects_.sync({items.data(),n},
            {float(presented_eye_.x),float(presented_eye_.y),float(presented_eye_.z)});
    }

    void preview_submitted(unsigned step,unsigned frame) const {
        if (!verify_visuals_ || !preview_mode_) return;
        if (staged_preview_) std::cout << "RUNNER_PREVIEW_STANDIN step=" << step
            << " desired=" << desired_preview_ << " visible=" << preview_visible_fighter().value_or(0)
            << " alpha=" << preview_standin_opacity() << '\n';
        std::cout << "RUNNER_PREVIEW_VFX level=" << level_id_ << " step=" << step << " frame=" << frame
                  << " tick=" << preview_tick_ << " epoch=" << preview_epoch_
                  << " requested=" << preview_fx_.requested << " accepted=" << preview_fx_.accepted
                  << " missing=" << preview_fx_.missing << " invalid=" << preview_fx_.invalid
                  << " paused_discard=" << preview_fx_.paused << " budget_dropped=" << preview_fx_.overflow
                  << " active=" << preview_fx_.active << " submitted=" << preview_fx_.draw.rendered
                  << " draw_dropped=" << preview_fx_.draw.dropped << '\n';
    }

    filament::math::float4 background() const {
        if (!environment_) return {.035f,.055f,.085f,1.f};
        const auto c = rgb(environment_->background_rgb);
        return {c.x,c.y,c.z,1.f};
    }

    void prepare_water(Camera& camera,uint32_t w,uint32_t h) {
        using waterengine::runner::SceneWater;
        using filament::math::float4;
        water_capture_pending_=false;
        if (!environment_ || !environment_->water || !water_.ready()) {
            water_.set_enabled(false);
            for(auto& extra:extra_waters_) if(extra)extra->set_enabled(false);
            screen_vfx_.set_underwater(float4{},float4{});
            return;
        }
        const auto& env=*environment_;
        std::array<const SceneWater*,waterengine::runner::scene_water_max_surfaces> specs{&*env.water};
        const size_t count=1+std::min(env.additional_waters.size(),specs.size()-1);
        for(size_t k=1;k<count;++k)specs[k]=&env.additional_waters[k-1];
        for(size_t k=0;k<extra_waters_.size();++k){
            auto& extra=extra_waters_[k];
            if(k+1>=count){if(extra)extra->set_enabled(false);continue;}
            if(!extra){
                extra=std::make_unique<FilamentWater>(engine_,scene_);
                if(!extra->init(water_material_path_))
                    std::cerr<<"RUNNER_WATER_FALLBACK reason=additional_surface_not_available index="<<k+1<<'\n';
            }
        }
        const uint64_t tick=preview_mode_?preview_tick_:combat_tick_.value_or(presentation_step_-ambient_started_);
        const auto eye=camera.getPosition();
        bool needs_source=false;
        const SceneWater* medium=nullptr;
        for(size_t k=0;k<count;++k){
            const auto& s=*specs[k];
            needs_source|=s.refraction_percent>0;
            if(s.underwater_percent>0 && eye.y<double(s.level_cm)*.01 &&
               waterengine::runner::scene_water_contains(s,eye.x,eye.z) &&
               (!medium || s.level_cm>medium->level_cm)) medium=&s;
        }
        water_capture_pending_=needs_source && water_.supports_refraction() && water_source_.prepare(scene_,camera,w,h);
        if(needs_source && !water_capture_pending_ && verify_visuals_ && !reported_water_optics_){
            std::cout<<"RUNNER_WATER_REFRACTION_FALLBACK reason=missing_source\n";
            reported_water_optics_=true;
        }
        if (medium) {
            const auto c=rgb(medium->color_rgb);
            screen_vfx_.set_underwater({medium->center_x_cm*.01f,medium->level_cm*.01f,
                 medium->center_z_cm*.01f,medium->size_cm*.005f},{c.x,c.y,c.z,medium->underwater_percent*.01f});
            if(verify_visuals_ && !reported_water_medium_)
                std::cout<<"RUNNER_WATER_UNDERWATER level_cm="<<medium->level_cm<<" strength="<<medium->underwater_percent<<'\n';
        } else screen_vfx_.set_underwater(float4{},float4{});
        reported_water_medium_=(medium!=nullptr);
        const auto* cycle=day_frame_?&day_frame_->frame:nullptr;
        const float yaw=(cycle?cycle->sun_yaw_degrees:float(env.key_yaw_degrees))*.01745329252f;
        const float el=(cycle?cycle->sun_elevation_degrees:float(env.key_elevation_degrees))*.01745329252f;
        const filament::math::float3 sun_dir{std::sin(yaw)*std::cos(el),std::sin(el),std::cos(yaw)*std::cos(el)};
        const auto kc=rgb(env.key_rgb);
        auto sun_color=float4{kc.x*1.15f,kc.y*1.15f,kc.z*1.15f,1.f};
        if(cycle){
            const auto color=filament::Color::cct(cycle->cct_kelvin)*(cycle->key_percent*.0115f);
            sun_color={color.r,color.g,color.b,1.f};
        }
        for(size_t k=0;k<count;++k){
            auto* surface=k?extra_waters_[k-1].get():&water_;
            if(!surface || !surface->ready())continue;
            surface->style_field(style_front_.texture());
            const auto& s=*specs[k];
            // One reflection update budget per frame for multi-surface scenes.
            // The singleton still uses its original authored interval verbatim.
            const bool refresh=count==1 || presentation_step_%count==k;
            const uint64_t frame=count==1?presentation_step_:presentation_step_/count;
            surface->prepare(s,float(tick%216000)/60.f,w,h,frame,{eye.x,eye.y,eye.z},
                water_scene_depth_,water_scene_depth_!=nullptr,sun_dir,sun_color,tick,
                water_capture_pending_?water_source_.color():nullptr,
                water_capture_pending_?water_source_.depth():nullptr,refresh);
        }
        if(verify_visuals_ && (count>1 || needs_source || !env.water->ripple_sources.empty()) && !reported_water_optics_){
            reported_water_optics_=true;
            std::cout<<"RUNNER_WATER_OPTICS surfaces="<<count<<" refraction="<<water_capture_pending_
                <<" width="<<(water_capture_pending_?water_source_.width():0)
                <<" height="<<(water_capture_pending_?water_source_.height():0)<<'\n';
            for(size_t k=0;k<count;++k)
                std::cout<<"RUNNER_WATER_SURFACE index="<<k<<" level_cm="<<specs[k]->level_cm
                    <<" wave_sources="<<specs[k]->ripple_sources.size()<<'\n';
        }
    }
    void prepare_effect_depth(Renderer& renderer,Camera& camera,uint32_t w,uint32_t h) {
        const bool water_depth = water_.ready() && environment_ && environment_->water;
        if(!effects_.wants_soft_depth() && !water_depth){
            effects_.bind_soft_depth(nullptr);
            water_scene_depth_=nullptr;
            return;
        }
        fx_depth_.begin();
        fx_depth_.add(level_.asset);
        for(const auto& a:actors_)fx_depth_.add(a.asset);
        for(const auto& a:attachments_)fx_depth_.add(a.asset);
        const auto plants=environment_&&environment_->effects&&environment_->effects->wind.profile!=
                          waterengine::vfx::PlantWindProfile::legacy;
        for(const auto& [id,m]:script_scene_models_)
            if(m.instance&&(!plants||m.instance->in_scene))fx_depth_.add(m.instance->instance);
        unsigned plant_batches=0;
        if(plants) for(const auto& [_,pool]:scene_model_pools_)if(pool.batch_renderer)
            pool.batch_renderer->for_each_active_renderable([&](utils::Entity batch){
                fx_depth_.add(batch); ++plant_batches;
            });
        const auto depth=fx_depth_.render(renderer,camera,w,h);
        water_scene_depth_=depth;
        effects_.bind_soft_depth(depth);
        if(verify_visuals_ && !reported_soft_depth_) {
            reported_soft_depth_=true;
            if(plants)std::cout<<"RUNNER_PLANT_DEPTH active_batches="<<plant_batches<<'\n';
            std::cout << "RUNNER_VFX_SOFT_DEPTH active=" << bool(depth) << " viewport=" << w << 'x' << h << '\n';
        }
    }
    bool preview_object_exposure_enabled() const noexcept {
        return preview_mode_ && environment_ && environment_->effects &&
            environment_->effects->motion_blur.objects;
    }
    struct ExposurePose {
        gltfio::Animator* animator{};
        Playback playback{};
        size_t clip{};
        float duration{}, age{}, current{};
        bool attachment{}, shifted{};
    };
    void record_exposure_pose(gltfio::Animator* animator, size_t clip, const Playback& playback,
                              float duration, float age, float current, bool attachment=false) {
        if (duration<=0 || age<=0 || playback.speed<=0) return;
        size_t slot=exposure_count_;
        for(size_t i=0;i<exposure_count_;++i) if(exposure_poses_[i].animator==animator){slot=i;break;}
        if(slot==exposure_poses_.size()) {
            if(!attachment) return;
            --slot;
        }
        exposure_poses_[slot]={animator,playback,clip,duration,age,current,attachment,false};
        if(slot==exposure_count_)++exposure_count_;
    }
    bool place_object_exposure(float tick_fraction) {
        const float sub=std::clamp(tick_fraction,0.f,1.f);
        size_t sampled=0;
        bool attachment=false;
        for(size_t i=0;i<exposure_count_;++i) {
            auto& p=exposure_poses_[i];
            const float t=sample(p.playback,p.duration,std::max(0.f,p.age-sub/60.f));
            // A hard loop wrap is a cut, not a great distance traveled backwards.
            p.shifted=t<p.current && p.current-t<=sub/60.f*p.playback.speed+.00005f;
            if (!p.shifted) continue;
            p.animator->applyAnimation(p.clip,t);
            p.animator->updateBoneMatrices();
            attachment|=p.attachment;
            ++sampled;
        }
        if(attachment)pose_attachment(0);
        exposure_debris_shifted_=gpu_debris_.use_earlier_subframe(sub);
        if (verify_visuals_ && (sampled || exposure_debris_shifted_) && exposure_report_frame_!=presentation_step_) {
            exposure_report_frame_=presentation_step_;
            std::cout<<"RUNNER_OBJECT_EXPOSURE sampled_poses="<<sampled<<" debris="<<exposure_debris_shifted_
                     <<" exposure_samples=2 tick_fraction="<<sub<<'\n';
        }
        return sampled || exposure_debris_shifted_;
    }
    void restore_object_exposure() {
        bool attachment=false;
        for(size_t i=0;i<exposure_count_;++i) {
            auto& p=exposure_poses_[i];
            if (!p.shifted) continue;
            p.animator->applyAnimation(p.clip,p.current);
            p.animator->updateBoneMatrices();
            attachment|=p.attachment;
            p.shifted=false;
        }
        if(attachment)pose_attachment(0);
        if(exposure_debris_shifted_)gpu_debris_.restore_subframe();
        exposure_debris_shifted_=false;
    }
    bool check_object_exposure_before_frame() const noexcept {
        return (preview_object_exposure_enabled() && screen_vfx_.object_exposure_supported()) ||
            screen_vfx_.object_exposure_live();
    }
    void capture_object_exposure_before_frame(Renderer& renderer,uint32_t w,uint32_t h) {
        if (!preview_object_exposure_enabled()) {
            screen_vfx_.clear_object_exposure();
            return;
        }
        float fraction=environment_->effects->motion_blur.shutter_degrees/360.f;
        if(cinema_sample_)fraction=cinema_sample_->camera.shutter_deg/360.f;
        if(director_ && director_->data.options && director_->data.options->shutter_degrees &&
           director_fraction(*director_)>=0)
            fraction=*director_->data.options->shutter_degrees/360.f;
        ScreenObjectExposure exposure{};
        if (!exposure_paused_ && fraction>0 && (exposure_count_ || gpu_debris_.subframe_possible(fraction))) {
            exposure={this,
                [](void* p,float t){return static_cast<ProjectVisuals*>(p)->place_object_exposure(t);},
                [](void* p){static_cast<ProjectVisuals*>(p)->restore_object_exposure();},
                fraction};
        }
        const OpticalCoveragePass coverage(view_, scene_coverage_ || level_.optical_coverage);
        screen_vfx_.capture_object_exposure(renderer,view_,w,h,exposure);
    }
    // Draws the main view. When any active flow cue carries a valid
    // `local_volume`, the scene is rendered to an offscreen HDR colour + depth
    // target and composited through vfx_screen.filamat; otherwise this is the
    // exact legacy `renderer.render(view_)` path.
    bool prepare_plate_frame(unsigned w,unsigned h) {
        plate_prepared_=false;
        if(!preview_mode_||!plate_tick_||!plate_requested_){
            if(plate_pipeline_)plate_pipeline_->off();
            plate_failed_=nullptr;
            return false;
        }
        if(plate_failed_==plate_requested_)return false;
        try {
            if(!plate_pipeline_)plate_pipeline_=std::make_unique<desktop::PlatePipeline>(engine_);
            plate_prepared_=plate_pipeline_->prepare(*plate_requested_,*plate_tick_,w,h);
        } catch(const std::exception& e){
            plate_failed_=plate_requested_;plate_pipeline_.reset();
            std::cerr<<"RUNNER_PLATE_FALLBACK level="<<level_id_<<" reason="<<e.what()<<'\n';
        }
        return plate_prepared_;
    }
    void render_scene(Renderer& renderer, Camera& camera, uint32_t w, uint32_t h) {
        if(plate_prepared_ && plate_pipeline_ && plate_pipeline_->render(renderer))return;
        const auto eye = camera.getPosition();
        text_cards_.updateCamera(float(eye.x), float(eye.y), float(eye.z));
        std::array<ScreenVolume, waterengine::vfx::volume_max_active> volumes{};
        size_t count = 0;
        ScreenFilm film{};
        ScreenLens lens{};
        ScreenGroundFog ground_fog{};
        ScreenGrade stage_grade{};
        ScreenMotionBlur motion_blur{};
        ScreenThresholdBloom threshold_bloom{};
        const auto srgb = [](int shift, int packed) {
            const float c = float((packed >> shift) & 255) / 255.f;
            return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
        };
        if (environment_ && environment_->effects) {
            const auto& fx = *environment_->effects;
            film.enabled = fx.film.enabled;
            film.grain = fx.film.grain_percent * .01f;
            film.grain_size = fx.film.grain_size_percent * .01f;
            film.dither = fx.film.dither_percent * .01f;
            film.halation = fx.film.halation_percent * .01f;
            film.halation_threshold = fx.film.halation_threshold_percent * .01f;
            film.highlight_rolloff = fx.film.highlight_rolloff_percent * .01f;
            lens.enabled = fx.lens.enabled;
            lens.cx = fx.lens.center_x_permille * .001f;
            lens.cy = fx.lens.center_y_permille * .001f;
            lens.radius = fx.lens.radius_percent * .01f;
            lens.strength = fx.lens.strength_percent * .01f;
            lens.edge_fade = fx.lens.edge_fade_percent * .01f;
            lens.bend_volume = fx.lens.bend_volume;
            lens.thin_ring = fx.lens.thin_ring;
            lens.ring_width_px_percent = float(fx.lens.ring_width_px_percent);
            lens.ring_gain = fx.lens.ring_gain_percent * .01f;
            if (lens.enabled && !fx.lens.deflection_lut.empty()) {
                const auto lut_path = path_utf8(fx.lens.deflection_lut);
                if (lut_path != lens_lut_path_) {
                    if (screen_vfx_.load_lens_lut(lut_path)) lens_lut_path_ = lut_path;
                    else std::cerr << "RUNNER_LENS_FALLBACK reason=missing_lut\n";
                }
                if (!screen_vfx_.has_lens_lut()) lens.enabled = false;
            } else if (lens.enabled) lens.enabled = false;
            const auto& g = fx.ground_fog;
            ground_fog.enabled = g.enabled;
            ground_fog.ground_y = g.ground_y_cm * .01f;
            ground_fog.height = g.height_cm * .01f;
            ground_fog.density = g.density_percent * .01f;
            ground_fog.color_linear = {srgb(16, g.color_rgb), srgb(8, g.color_rgb), srgb(0, g.color_rgb)};
            ground_fog.noise_scale = g.noise_scale_percent * .01f;
            // Deterministic advection clock: presentation steps at 60 Hz, never wall time.
            ground_fog.time = float(presentation_step_) / 60.f * (g.noise_speed_percent * .01f);
            ground_fog.max_distance = g.max_distance_cm * .01f;
            ground_fog.steps = float(g.steps);
            ground_fog.top_fade = g.top_fade_percent * .01f;
            const auto& gr = fx.grade;
            stage_grade.enabled = gr.enabled;
            stage_grade.temperature = gr.temperature_percent * .01f;
            stage_grade.tint = gr.tint_percent * .01f;
            stage_grade.contrast = gr.contrast_percent * .01f;
            stage_grade.saturation = gr.saturation_percent * .01f;
            stage_grade.style = gr.style;
            stage_grade.lut_strength = gr.lut_strength_percent * .01f;
            stage_grade.lut_active = false;
            if (gr.enabled && !gr.lut.empty()) {
                const auto lut_path = path_utf8(gr.lut);
                if (lut_path != grade_lut_path_) {
                    if (screen_vfx_.load_grade_lut(lut_path)) {
                        grade_lut_path_ = lut_path;
                        grade_lut_failed_path_.clear();
                    } else if (lut_path != grade_lut_failed_path_) {
                        grade_lut_failed_path_ = lut_path;
                        std::cerr << "RUNNER_GRADE_LUT_FALLBACK reason=invalid_lut\n";
                    }
                }
                stage_grade.lut_active = !grade_lut_path_.empty() && grade_lut_path_ == lut_path;
                if (verify_visuals_ && lut_path != grade_lut_logged_path_) {
                    grade_lut_logged_path_ = lut_path;
                    std::cout << "RUNNER_GRADE_LUT size=" << screen_vfx_.grade_lut_size()
                        << " active=" << (stage_grade.lut_active ? 1 : 0)
                        << " strength_percent=" << gr.lut_strength_percent << '\n';
                }
            }
            grade_lut_active_ = stage_grade.lut_active;
            const auto& mb = fx.motion_blur;
            motion_blur.enabled = mb.enabled;
            motion_blur.shutter_fraction = mb.shutter_degrees / 360.f;
            if(cinema_sample_)motion_blur.shutter_fraction=cinema_sample_->camera.shutter_deg/360.f;
            motion_blur.samples = mb.samples;
            motion_blur.max_blur_px = float(mb.max_blur_px);
            if (director_ && director_->data.options && director_->data.options->shutter_degrees) {
                if (director_fraction(*director_) >= 0) {
                    motion_blur.shutter_fraction = *director_->data.options->shutter_degrees / 360.f;
                    if (verify_visuals_) {
                        static int cue_shutter_logs = 0;
                        if (cue_shutter_logs++ < 3) {
                            std::cout << "RUNNER_CAMERA_CUE_SHUTTER shutter_degrees="
                                << *director_->data.options->shutter_degrees << '\n';
                        }
                    }
                }
            }
            const auto& tb = fx.threshold_bloom;
            threshold_bloom.enabled = tb.enabled;
            threshold_bloom.threshold = tb.threshold_percent * .01f;
            threshold_bloom.knee = threshold_bloom.threshold * (tb.knee_percent * .01f);
            threshold_bloom.core_radius_px = float(tb.core_radius_px);
            threshold_bloom.halo_radius_px = float(tb.halo_radius_px);
            threshold_bloom.intensity = tb.intensity_percent * .01f;
            threshold_bloom.halo = tb.halo_percent * .01f;
        }
        std::string active_atlas;
        for (const auto& cue : active_flow_cues_) {
            const auto at = manifest_.flow_ribbons.find(cue.preset);
            if (at == manifest_.flow_ribbons.end()) continue;
            if (!at->second.local_volume.field.empty()) {
                active_atlas = path_utf8(at->second.local_volume.field);
                break;
            }
        }
        if (!active_atlas.empty() && active_atlas != volume_atlas_path_) {
            if (screen_vfx_.load_volume_atlas(active_atlas)) volume_atlas_path_ = active_atlas;
            else std::cerr << "RUNNER_VOLUME_ATLAS_FALLBACK reason=load_failed\n";
        }
        for (const auto& cue : active_flow_cues_) {
            const auto at = manifest_.flow_ribbons.find(cue.preset);
            if (at == manifest_.flow_ribbons.end()) continue;
            const auto& lv = at->second.local_volume;
            const float gain = std::clamp(cue.gain, 0.f, 4.f);
            if (!lv.enabled || !lv.valid() || gain <= 0.001f) continue;
            if (count >= volumes.size()) break;
            auto& v = volumes[count++];
            for (int i = 0; i < 3; ++i) {
                v.min_m[i] = float(lv.min_cm[i]) * .01f;
                v.max_m[i] = float(lv.max_cm[i]) * .01f;
            }
            v.color_linear = {srgb(16, lv.color_rgb), srgb(8, lv.color_rgb), srgb(0, lv.color_rgb)};
            v.emission = lv.emission_percent * .01f * gain;
            v.absorption = lv.absorption_percent * .01f * gain;
            v.steps = float(lv.steps);
            v.noise_scale = 0.42f * float(lv.noise_scale_percent) * .01f;
            v.seed = float(lv.seed);
            v.time = (float(cue.tick) / 60.f) * float(lv.noise_speed_percent) * .01f;
            v.softness = float(lv.falloff_percent) * .01f;
            v.hole = float(lv.hole_percent) * .01f;
            v.smoke_absorption = lv.smoke_absorption_percent * .01f * gain;
            v.self_shadow = lv.self_shadow_percent * .01f;
            v.detail_erosion = lv.detail_erosion_percent * .01f;
            v.detail_scale = lv.detail_scale_percent * .01f;
            v.detail_speed = lv.detail_speed_percent * .01f;
            v.warp = lv.warp_percent * .01f;
            v.swirl = lv.swirl_percent * .01f;
            v.core_power = lv.core_power_percent * .01f;
            v.textured = !lv.field.empty() && screen_vfx_.has_volume_atlas() &&
                         path_utf8(lv.field) == volume_atlas_path_;
        }
        // W3 water surface: mirrored camera pass scheduled by prepare_water().
        // Material parameters were already finalized before any render call
        // this frame, so this only submits the reflection render pass.
        if (environment_ && environment_->water && water_.ready()) {
            const bool multiple=!environment_->additional_waters.empty();
            if (water_capture_pending_ || multiple) {
                water_.exclude_auxiliary(true);
                for(auto& extra:extra_waters_)if(extra)extra->exclude_auxiliary(true);
                if(water_capture_pending_)water_source_.render(renderer);
                water_.render_reflection_pass(renderer,camera);
                for(auto& extra:extra_waters_)if(extra && extra->active())extra->render_reflection_pass(renderer,camera);
                water_.exclude_auxiliary(false);
                for(auto& extra:extra_waters_)if(extra)extra->exclude_auxiliary(false);
            } else water_.render_reflection_pass(renderer,camera);
        }
        if (verify_visuals_ && environment_ && environment_->water && water_.ready()) {
            const auto& wcfg=*environment_->water;
            if(!reported_water_) {
                reported_water_=true;
                std::cout << "RUNNER_WATER enabled=1 level_cm=" << wcfg.level_cm
                    << " size_cm=" << wcfg.size_cm << " center_cm=" << wcfg.center_x_cm
                    << ',' << wcfg.center_z_cm << " color_rgb=" << wcfg.color_rgb
                    << " opacity_percent=" << wcfg.opacity_percent
                    << " ripple_percent=" << wcfg.ripple_percent
                    << " reflection_clip_below_water=" << (wcfg.reflection_clip_below_water ? 1 : 0)
                    << " reflection_percent=" << wcfg.reflection_percent
                    << " reflection_scale_percent=" << wcfg.reflection_scale_percent
                    << " reflection_interval_frames=" << wcfg.reflection_interval_frames
                    << " wave_amplitude_cm=" << wcfg.wave_amplitude_cm
                    << " wave_scale_cm=" << wcfg.wave_scale_cm
                    << " material=water.filamat\n";
            }
            if(water_.has_depth_bound() && !reported_water_depth_) {
                reported_water_depth_=true;
                std::cout << "RUNNER_WATER_DEPTH active=1\n";
            }
            if(water_.reflection_rendered_this_frame() && !reported_water_reflection_) {
                reported_water_reflection_=true;
                std::cout << "RUNNER_WATER_REFLECTION active=1 width=" << water_.reflection_width()
                    << " height=" << water_.reflection_height()
                    << " scale_percent=" << wcfg.reflection_scale_percent
                    << " interval_frames=" << wcfg.reflection_interval_frames
                    << " clip_below_water=" << (wcfg.reflection_clip_below_water ? 1 : 0) << '\n';
            }
        }
        if (environment_ && environment_->effects && environment_->effects->gpu_debris.emission.enabled) {
            const auto t=preview_mode_?preview_tick_:combat_tick_.value_or(presentation_step_-ambient_started_);
            gpu_debris_.sync(environment_->effects->gpu_debris,t,verify_visuals_);
        }
        // Resolve stochastic transparency in the main color pass only.
        const OpticalCoveragePass coverage(view_, scene_coverage_ || level_.optical_coverage);
        const bool object_composition=preview_object_exposure_enabled() && screen_vfx_.object_exposure_supported();
        const bool composited=(count || film.enabled || lens.enabled || ground_fog.enabled || stage_grade.enabled ||
             motion_blur.enabled || threshold_bloom.enabled || screen_vfx_.underwater_active() || object_composition) &&
            screen_vfx_.ready() &&
            screen_vfx_.render(renderer, view_, camera, w, h, volumes, count, grade_, film, lens,
                               ground_fog, stage_grade, motion_blur, threshold_bloom, presentation_step_, object_composition);
        if (!composited) renderer.render(&view_);
    }
    void feedback(const VisualSelection& selection, const we_match_frame_v1& frame) {
        if (!effects_.initialized()) return;
        if (slow_sample_.holding) {
            fx_lights_pending_={}; sync_effect_lights();
            effects_.sync({}, {float(camera_eye_.x),float(camera_eye_.y),float(camera_eye_.z)});
            return;
        }
        namespace vf = waterengine::vfx;
        std::array<vf::VfxDrawItem, 96 + 72 + WE_PROJECTILE_MAX_V2 + FilamentMeleeClash::max_billboards + 96> items{};
        size_t n = 0;
        const auto push = [&](vf::Vec3 pos, vf::Color4 col, float size, vf::MeshShape mesh,
                              float roll = 0.f, bool spark = false) {
            if (n >= items.size() || col.a <= 0.f) return;
            auto& d = items[n++];
            d.primitive = spark ? vf::PrimitiveKind::Billboard : vf::PrimitiveKind::Mesh;
            d.shape = mesh; d.blend = vf::BlendMode::Additive;
            d.falloff = spark ? vf::FalloffMode::Radial : vf::FalloffMode::RingBand;
            d.position = pos; d.color = col; d.scale = {size,size,size};
            d.euler_rad.z = roll;
            d.emissive = {col.r*.72f,col.g*.72f,col.b*.72f};
        };
        const auto color = [&](size_t i, float alpha) {
            const auto rgb = manifest_.characters.at(selection.roster[i]).effect_rgb;
            return vf::Color4{float((rgb>>16)&255u)/255.f, float((rgb>>8)&255u)/255.f,
                 float(rgb&255u)/255.f, rgb ? alpha : 0.f};
        };
        constexpr float units = 6000.f;
        // Reserve presentation capacity for live gameplay projectiles before transient effects.
        if (selection.projectiles) {
            for (uint32_t j=0;j<selection.projectiles->count;++j) {
                const auto& q=selection.projectiles->live[j];
                const auto seat=q.owner-1u;
                const auto& character=manifest_.characters.at(selection.roster[seat]);
                const auto authored=character.projectile_effects.find(q.skill_slot);
                const vf::Vec3 point{q.x/units,q.y/units,q.z/units};
                if (authored==character.projectile_effects.end()) {
                    // Unbound native skills keep a neutral particle, still at native Y.
                    push(point,color(seat,.75f),.87f,vf::MeshShape::Quad,0,true);
                    continue;
                }
                if (n>=items.size()) break;
                const auto& style=authored->second;
                auto& item=items[n++];
                item.primitive=vf::PrimitiveKind::Billboard;
                item.blend=vf::BlendMode::Additive;
                item.texture_slot=style.texture;
                const auto age=selection.projectiles->tick-q.born_tick;
                const uint32_t cell=(age/uint32_t(style.ticks_per_frame))%uint32_t(style.frames);
                const float stride=1.f/style.frames;
                const float inset=.5f/style.atlas_width;
                item.uv_scale_x=stride-2*inset;
                item.uv_offset_x=cell*stride+inset;
                const auto rise=waterengine::runner::projectile_visual_row_cm(q.member,style.visual_row_columns,
                                                                            style.visual_row_step_y_cm);
                item.position={point.x,point.y+(style.pivot_y_cm+rise)*.01f,point.z};
                item.scale={style.width_cm*.01f,style.height_cm*.01f,1.f};
                item.color={1.f,1.f,1.f,.95f};
                item.euler_rad.z=float(age)*style.roll_per_second*.000290888209f;
                if (style.align_velocity) {
                    using namespace filament::math;
                    const float3 p{item.position.x,item.position.y,item.position.z};
                    const float3 toward=float3{float(camera_eye_.x),float(camera_eye_.y),float(camera_eye_.z)}-p;
                    const float3 velocity{float(q.vx),float(q.vy),float(q.vz)};
                    if (dot(toward,toward)>.001f && dot(velocity,velocity)>1.f) {
                        const float3 front=normalize(toward);
                        const float3 up=std::abs(front.y)<.96f ? float3{0.f,1.f,0.f} : float3{1.f,0.f,0.f};
                        const float3 right=normalize(cross(up,front));
                        const float x=dot(velocity,right), y=dot(velocity,cross(front,right));
                        if (x*x+y*y>1.f) item.euler_rad.z+=std::atan2(y,x);
                    }
                }
                if (verify_visuals_) std::cout << "RUNNER_PROJECTILE_VFX tick=" << frame.tick
                    << " round=" << frame.round << " seat=" << q.owner << " role=" << selection.roster[seat]
                    << " slot=" << q.skill_slot << " seq=" << q.sequence << " member=" << q.member
                    << " born=" << q.born_tick << " expires=" << q.expires_tick 
                    << " center=" << q.x << ',' << q.y << ',' << q.z
                    << " velocity=" << q.vx << ',' << q.vy << ',' << q.vz << " cell=" << cell << '\n';
            }
        }
        const auto visual_tick = combat_tick_.value_or(frame.tick) + ending_visual_ticks_;
        for (size_t i=0;i<2;++i) {
            const auto& a = actors_[i];
            const vf::Vec3 p{frame.x[i]/units, a.elevation+a.height*.48f, frame.z[i]/units};
            const auto& character=manifest_.characters.at(selection.roster[i]);
            const auto slot=selection.confirmed ? selection.confirmed->action_slot[i] : 0u;
            const auto authored=character.action_effects.find(slot);
            if (authored!=character.action_effects.end()) {
                if (character.action_effects_authority && selection.melee && selection.pose &&
                        n<items.size()) {
                    const auto& volume=selection.melee->actors[i];
                    if (waterengine::runner::active_melee_surface(volume,*selection.pose,unsigned(i),slot)) {
                        const auto tint=rgb(manifest_.effects.at(authored->second.front().effect).rgb);
                        auto& edge=items[n++];
                        edge.primitive=vf::PrimitiveKind::Mesh;
                        edge.shape=volume.sides==4?vf::MeshShape::Prism4:volume.sides==6?vf::MeshShape::Prism6:
                                   volume.sides==8?vf::MeshShape::Prism8:vf::MeshShape::Prism12;
                        edge.blend=vf::BlendMode::Additive;
                        edge.falloff=vf::FalloffMode::RingBand;
                        edge.position={volume.x/units,volume.y/units,volume.z/units};
                        edge.scale={volume.radius_x/units,volume.half_height_y/units,volume.radius_z/units};
                        edge.rotation_xyzw[0]=volume.qx/16384.f; edge.rotation_xyzw[1]=volume.qy/16384.f;
                        edge.rotation_xyzw[2]=volume.qz/16384.f; edge.rotation_xyzw[3]=volume.qw/16384.f;
                        const float part=float(volume.action_tick-volume.active_from)/
                            float(volume.active_until-volume.active_from);
                        edge.color={tint.x,tint.y,tint.z,.42f-.16f*part};
                        edge.emissive={tint.x*.7f,tint.y*.7f,tint.z*.7f};
                        if (verify_visuals_) std::cout << "RUNNER_MELEE_SURFACE tick=" << frame.tick
                            << " round=" << frame.round << " seat=" << i+1 << " role=" << selection.roster[i]
                            << " slot=" << slot << " serial=" << volume.action_serial << " age=" << volume.action_tick
                            << " from=" << volume.active_from << " until=" << volume.active_until
                            << " center=" << volume.x << ',' << volume.y << ',' << volume.z
                            << " radii=" << volume.radius_x << ',' << volume.half_height_y << ',' << volume.radius_z
                            << " q=" << volume.qx << ',' << volume.qy << ',' << volume.qz << ',' << volume.qw
                            << " sides=" << volume.sides << '\n';
                    }
                }
                const auto age=waterengine::runner::read_action_age(selection.pose ? &*selection.pose : nullptr,
                                                                    i,a.pose,frame);
                if (age) for (const auto& cue:authored->second) {
                    const auto& effect=manifest_.effects.at(cue.effect);
                    if (*age<cue.start_tick || *age-cue.start_tick>=uint32_t(effect.life_ticks) ||
                            n>=items.size()) continue;
                    const auto dt=*age-cue.start_tick;
                    const auto t=float(dt)/float(effect.life_ticks);
                    const float sy=std::sin(a.yaw),cy=std::cos(a.yaw);
                    const auto& o=cue.offset_cm;
                    const vf::Vec3 anchor{p.x+.01f*(cy*o[0]+sy*o[2]),a.elevation+.02f+.01f*o[1],
                                          p.z+.01f*(cy*o[2]-sy*o[0])};
                    auto d=effect_draw_item({anchor,&effect,0,0},t);
                    const float size=.01f*float(effect.size_cm)*(float(cue.scale_percent)*.01f);
                    const float fade=1.f-t*t;
                    d.scale={size,size,size};
                    const float opacity=cue.opacity_percent ? *cue.opacity_percent*.01f :
                        (character.action_effects_authority ? .16f : .92f);
                    if (opacity<=0.f) continue;
                    d.color.a=opacity*fade;
                    const float half=a.yaw*.5f;
                    const float spin=cue.sweep_degrees*t*.00872664626f;
                    const auto& q=cue.rotation;
                    using filament::math::quatf;
                    const auto rotation=quatf{std::cos(half),0,std::sin(half),0} *
                        quatf{q[3],q[0],q[1],q[2]} * quatf{std::cos(spin),0,std::sin(spin),0};
                    d.rotation_xyzw[0]=rotation.x; d.rotation_xyzw[1]=rotation.y;
                    d.rotation_xyzw[2]=rotation.z; d.rotation_xyzw[3]=rotation.w;
                    items[n++]=d;
                    if (verify_visuals_) std::cout << "RUNNER_ACTION_VFX tick=" << frame.tick
                        << " round=" << frame.round << " seat=" << i+1 << " role=" << selection.roster[i]
                        << " slot=" << slot << " serial=" << a.action_serial << " age=" << *age
                        << " start=" << cue.start_tick << " effect=" << cue.effect << '\n';
                }
            }
            const bool stale_legacy=selection.confirmed && !slot && !character.action_effects.empty();
            if (a.fx_slash > visual_tick && authored==character.action_effects.end() && !stale_legacy) {
                const float life = float(a.fx_slash-visual_tick)/13.f;
                const float dir = std::sin(a.yaw)>=0 ? 1.f : -1.f;
                const float sweep = dir * (life*1.65f-.96f);
                push({p.x+dir*.60f,p.y,p.z+.35f}, color(i, life*.88f),1.25f+(1-life)*1.35f,vf::MeshShape::Crescent,sweep);
                push({p.x+dir*.72f,p.y,p.z+.43f}, color(i,life*.61f),1.08f+(1-life)*1.35f,vf::MeshShape::Crescent,sweep+.12f);
                push({p.x+dir*1.05f,p.y+.18f,p.z+.49f},{1.f,.93f,.82f,life*.58f},life*.57f+.12f,
                     vf::MeshShape::Quad,sweep,true);
            }
            if (a.fx_hit > visual_tick) {
                const float life = float(a.fx_hit-visual_tick)/13.f;
                push(p,{1.f,.77f,.52f,life*.90f},.8f+life*.75f,vf::MeshShape::Quad,0,true);
                push(p,color(1-i,life*.68f),.75f+(1-life)*1.45f,vf::MeshShape::Ring);
                for (int j=0;j<5;++j) {
                    const float spread = 1.0f-life;
                    const float angle = j*1.256637f + frame.tick*.026f;
                    push({p.x+std::sin(angle)*spread*1.8f,p.y+std::cos(angle)*spread*1.5f,p.z+.30f},
                         color(1-i,life*.65f),.29f+life*.18f,vf::MeshShape::Quad,angle,true);
                }
            }
            if (a.pose == WE_POSE_GUARD && manifest_.characters.at(selection.roster[i]).effect_rgb)
                push({p.x,p.y,p.z+.45f},{.28f,.67f,.95f,.61f},a.height*.63f,vf::MeshShape::Ring,frame.tick*.05f);
        }
        if (manifest_.seat_marker_rgb) for (size_t i=0;i<2;++i) {
            const auto c = rgb((*manifest_.seat_marker_rgb)[i]);
            if (!(*manifest_.seat_marker_rgb)[i]) continue;
            // The renderer's Ring primitive is already in the ground XZ plane.
            push({frame.x[i]/units,.035f,frame.z[i]/units},{c.x,c.y,c.z,.37f},.81f,vf::MeshShape::Ring);
        }
        unsigned spray_count=0;
        fx_lights_pending_={};
        visit_effects(combat_tick_.value_or(presentation_step_), [&](const ScriptEffect& effect,float age) {
            append_effect(items,n,spray_count,effect,age);
            add_effect_light(effect,age,1.f,false);
        });
        sync_effect_lights();
        if(manifest_.melee_clash_feedback)
            melee_clash_.append(items,n,presentation_step_,environment_ && environment_->pbr.has_value());
        if (!selection.projectiles && selection.pose) for (unsigned j=0;j<selection.pose->projectile_count;++j) {
            const auto& q = selection.pose->projectiles[j];
            if (q.seat>1) continue;
            const vf::Vec3 pos{q.x/units,1.15f,q.z/units};
            push(pos,color(q.seat,.9f),1.03f,vf::MeshShape::Quad,0,true);
            push(pos,color(q.seat,.72f),.86f,vf::MeshShape::Crescent,frame.tick*.13f);
            push(pos,color(q.seat,.53f),1.3f,vf::MeshShape::Ring,frame.tick*.08f);
        }
        if(environment_ && environment_->weather && weather_embers_>0.f && !preview_mode_){
            const auto c=rgb(environment_->weather->ember_rgb);
            const float t=float(combat_tick_.value_or(presentation_step_-ambient_started_)%216000)/60.f;
            const float cx=(frame.x[0]+frame.x[1])/(2.f*units),
                        cz=(frame.z[0]+frame.z[1])/(2.f*units);
            for(unsigned i=0;i<12;++i){
                const float a=std::clamp(weather_embers_-float(i),0.f,1.f);
                if(a<.02f)break;
                const float phase=std::fmod(t*.22f+float(i)*.618034f,1.f);
                const float drift=std::sin(float(i)*4.17f);
                const float x=cx+7.0f*std::sin(float(i)*2.39996f+t*.105f)+phase*.55f;
                const float z=cz+8.0f*std::cos(float(i)*2.39996f+t*.067f);
                push({x,.28f+4.5f*(1.f-phase),z},{c.x,c.y,c.z,a*.7f*std::sin(phase*3.14159265f)},
                     .055f+.026f*std::abs(drift),vf::MeshShape::Quad,0,true);
            }
        }
        // E4 weather: deterministic rain streaks/curtains and optional water plane
        // with expanding ripple rings. All driven by the weather tick, no RNG state.
        if (weather_sampled_ && environment_ && !preview_mode_ && n < items.size()) {
            const float wt=float(combat_tick_.value_or(presentation_step_-ambient_started_)%216000)/60.f;
            const float wcx=(frame.x[0]+frame.x[1])/(2.f*units),
                        wcz=(frame.z[0]+frame.z[1])/(2.f*units);
            if (environment_->weather) {
                const auto& ws=weather_sample_;
                if (ws.rain>0.01f) {
                    const uint32_t rainRgb=ws.rain_rgb?ws.rain_rgb:0xb8c6d4u;
                    const auto rc=rgb(rainRgb);
                    const unsigned streaks=unsigned(std::lround(48.f*ws.rain));
                    for(unsigned i=0;i<streaks && n<items.size();++i){
                        const float seed=float(i)*0.61803399f;
                        const float phase=std::fmod(wt*(2.2f+seed*0.35f)*ws.rain_speed+seed*7.13f,1.f);
                        const float x=wcx+7.f*std::sin(seed*31.7f+wt*0.04f);
                        const float z=wcz+7.f*std::cos(seed*17.3f+wt*0.03f);
                        const float y=0.15f+(1.f-phase)*5.5f;
                        const float alpha=0.58f*ws.rain*std::sin(phase*3.14159265f);
                        auto& d=items[n++];
                        d.primitive=vf::PrimitiveKind::Billboard;
                        d.blend=vf::BlendMode::Alpha;
                        d.falloff=vf::FalloffMode::Ribbon;
                        d.position={x,y,z};
                        d.scale={0.032f, (0.55f+0.22f*std::sin(seed*9.1f))*ws.rain_streak_length, 1.f};
                        d.euler_rad.z=0.12f;
                        d.color={rc.x,rc.y,rc.z,alpha};
                        d.emissive={rc.x*.18f,rc.y*.18f,rc.z*.18f};
                    }
                    const unsigned curtains=unsigned(std::lround(4.f*ws.rain_curtain));
                    for(unsigned i=0;i<curtains && n<items.size();++i){
                        const float a=float(i)*1.5707963f+0.4f;
                        const float dist=5.5f+1.5f*std::sin(wt*0.05f+float(i));
                        auto& d=items[n++];
                        d.primitive=vf::PrimitiveKind::Billboard;
                        d.blend=vf::BlendMode::Alpha;
                        d.falloff=vf::FalloffMode::Radial;
                        d.position={wcx+std::cos(a)*dist,2.8f,wcz+std::sin(a)*dist};
                        d.scale={6.5f,7.0f,1.f};
                        d.color={rc.x,rc.y,rc.z,0.11f*ws.rain*ws.rain_curtain+
                                0.01f*ws.rain};
                        d.emissive={0.f,0.f,0.f};
                    }
                }
            }
            if (environment_->water && !water_.active()) {
                const auto& water=*environment_->water;
                const auto wc=rgb(water.color_rgb);
                auto& plane=items[n++];
                plane.primitive=vf::PrimitiveKind::Mesh;
                plane.shape=vf::MeshShape::Disc;
                plane.blend=vf::BlendMode::Alpha;
                plane.falloff=vf::FalloffMode::None;
                plane.position={wcx,float(water.level_cm)*.01f,wcz};
                const float radius=float(water.size_cm)*.005f;
                plane.scale={radius,1.f,radius};
                plane.color={wc.x,wc.y,wc.z,float(water.opacity_percent)*.01f};
                plane.emissive={wc.x*.08f,wc.y*.08f,wc.z*.08f};
                const unsigned ripples=unsigned(std::lround(8.f*float(water.ripple_percent)*.01f));
                for(unsigned i=0;i<ripples && n<items.size();++i){
                    const float seed=float(i)*0.75487766f;
                    const float phase=std::fmod(wt*0.32f+seed,1.f);
                    const float rr=0.35f+phase*3.4f;
                    auto& ring=items[n++];
                    ring.primitive=vf::PrimitiveKind::Mesh;
                    ring.shape=vf::MeshShape::Ring;
                    ring.blend=vf::BlendMode::Alpha;
                    ring.falloff=vf::FalloffMode::RingBand;
                    ring.position={wcx+(seed-0.5f)*6.5f,float(water.level_cm)*.01f+0.015f,
                                   wcz+(std::fmod(seed*3.7f,1.f)-0.5f)*6.5f};
                    ring.scale={rr,1.f,rr};
                    ring.color={std::min(1.f,wc.x+.28f),std::min(1.f,wc.y+.28f),std::min(1.f,wc.z+.28f),
                                (1.f-phase)*0.28f*float(water.ripple_percent)*.01f};
                    ring.emissive={0.f,0.f,0.f};
                }
            }
        }
        append_ambient_particles(items,n,
                (frame.x[0]+frame.x[1])/(2.f*units),
                (frame.z[0]+frame.z[1])/(2.f*units),
                combat_tick_.value_or(presentation_step_-ambient_started_));
        append_cycle_rain(items,n,float(presented_eye_.x),float(presented_eye_.z)-2.2f);
        const auto stats=effects_.sync({items.data(),n},
            {float(camera_eye_.x),float(camera_eye_.y),float(camera_eye_.z)});
        if (verify_visuals_ && stats.rendered && !reported_effects_) {
            reported_effects_=true;
            std::cout << "RUNNER_VISUAL_EFFECTS_OK items=" << stats.rendered << " dropped=" << stats.dropped << '\n';
        }
    }

    void deactivate() {
        combat_tick_.reset(); world_frozen_=false; slow_motion_={}; slow_sample_={};
        inspection_view(false);
        if (!level_.asset) return;
        release();
        set_environment(nullptr);
        director_.reset();
        preview_mode_ = false;
        camera_seeded_ = false;
        last_ = {};
    }

private:
    // Only an opted-in scene replaces the current sampling policy. Leaving
    // the scene restores the actual previous view options, including legacy.
    void scene_antialiasing(bool fxaa) {
        if (scene_fxaa_ == fxaa) return;
        inspection_view(false);
        if (fxaa) {
            scene_aa_before_ = view_.getAntiAliasing();
            scene_msaa_before_ = view_.getMultiSampleAntiAliasingOptions();
            auto msaa = scene_msaa_before_;
            msaa.enabled = false;
            msaa.sampleCount = 1;
            view_.setMultiSampleAntiAliasingOptions(msaa);
            view_.setAntiAliasing(View::AntiAliasing::FXAA);
        } else {
            view_.setMultiSampleAntiAliasingOptions(scene_msaa_before_);
            view_.setAntiAliasing(scene_aa_before_);
        }
        scene_fxaa_ = fxaa;
        if (verify_visuals_) {
            const auto& msaa = view_.getMultiSampleAntiAliasingOptions();
            std::cout << "RUNNER_SCENE_ANTIALIASING mode=" << (fxaa ? "fxaa" : "project")
                      << " samples=" << (msaa.enabled ? int(msaa.sampleCount) : 1)
                      << " fxaa=" << (view_.getAntiAliasing()==View::AntiAliasing::FXAA) << '\n';
        }
    }
    void inspection_view(bool active) {
        if (scene_fxaa_) active = false;
        if (active == inspection_active_) return;
        if (active) {
            saved_msaa_ = view_.getMultiSampleAntiAliasingOptions();
            saved_bloom_ = view_.getBloomOptions();
        }
        auto msaa = saved_msaa_;
        auto bloom = saved_bloom_;
        if (active) {
            msaa.enabled = true;
            msaa.sampleCount = 4;
            bloom.enabled = true;
            bloom.threshold = true;
            bloom.strength = .13f;
        }
        view_.setMultiSampleAntiAliasingOptions(msaa);
        view_.setBloomOptions(bloom);
        inspection_active_ = active;
        if (verify_visuals_) {
            const auto& samples = view_.getMultiSampleAntiAliasingOptions();
            const auto glow = view_.getBloomOptions();
            std::cout << "RUNNER_INSPECTION_VIEW active=" << active
                      << " samples=" << (samples.enabled ? int(samples.sampleCount) : 1)
                      << " bloom=" << (glow.enabled ? glow.strength : 0.f) << std::endl;
        }
    }

    [[noreturn]] static void fail(const std::string& why) { throw std::runtime_error(why); }
    static std::string path_utf8(const std::filesystem::path& p) {
        const auto s = p.u8string();
        return {s.begin(), s.end()};
    }
    Texture* make_projectile_atlas(const std::filesystem::path& path) {
        using namespace waterengine::runner;
        std::error_code ec;
        const auto bytes=std::filesystem::file_size(path,ec);
        if (ec || bytes<33 || bytes>projectile_atlas_max_bytes) return nullptr;
        std::ifstream stream(path,std::ios::binary);
        std::string raw(size_t(bytes),'\0');
        if (!stream.read(raw.data(),std::streamsize(bytes)) || stream.peek()!=std::ifstream::traits_type::eof())
            return nullptr;
        const auto bound=projectile_atlas_size(raw);
        if (!bound.w) return nullptr;
        SDL_IOStream* io=SDL_IOFromConstMem(raw.data(),raw.size());
        if (!io) return nullptr;
        const std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> source(SDL_LoadPNG_IO(io,true),&SDL_DestroySurface);
        if (!source || source->w!=int(bound.w) || source->h!=int(bound.h)) return nullptr;
        const std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> surface(
            SDL_ConvertSurface(source.get(),SDL_PIXELFORMAT_RGBA32),&SDL_DestroySurface);
        if (!surface) return nullptr;
        auto* texture=Texture::Builder().width(bound.w).height(bound.h).levels(1)
            .format(Texture::InternalFormat::SRGB8_A8).build(engine_);
        if (!texture) return nullptr;
        const size_t row=size_t(bound.w)*4;
        auto pixels=std::make_unique<uint8_t[]>(row*bound.h);
        for (size_t y=0;y<bound.h;++y)
            std::copy_n(static_cast<const uint8_t*>(surface->pixels)+y*surface->pitch,row,pixels.get()+y*row);
        texture->setImage(engine_,0,Texture::PixelBufferDescriptor(pixels.release(),row*bound.h,
            Texture::Format::RGBA,Texture::Type::UBYTE,
            [](void* address,size_t,void*){delete[] static_cast<uint8_t*>(address);}));
        return texture;
    }
    Texture* make_sprite_texture(const std::filesystem::path& path, int frames) {
        using namespace waterengine::runner;
        std::error_code ec;
        const auto bytes=std::filesystem::file_size(path,ec);
        if (ec || bytes<33 || bytes>projectile_atlas_max_bytes) return nullptr;
        std::ifstream stream(path,std::ios::binary);
        std::string raw(size_t(bytes),'\0');
        if (!stream.read(raw.data(),std::streamsize(bytes)) || stream.peek()!=std::ifstream::traits_type::eof())
            return nullptr;
        SDL_IOStream* io=SDL_IOFromConstMem(raw.data(),raw.size());
        if (!io) return nullptr;
        const std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> source(SDL_LoadPNG_IO(io,true),&SDL_DestroySurface);
        if (!source || source->w < 1 || source->h < 1 || source->w > 2048 || source->h > 1024 ||
            frames < 1 || frames > 8 || source->w % frames != 0) return nullptr;
        const std::unique_ptr<SDL_Surface,decltype(&SDL_DestroySurface)> surface(
            SDL_ConvertSurface(source.get(),SDL_PIXELFORMAT_RGBA32),&SDL_DestroySurface);
        if (!surface) return nullptr;
        const uint32_t w=uint32_t(source->w), h=uint32_t(source->h);
        auto* texture=Texture::Builder().width(w).height(h).levels(1)
            .format(Texture::InternalFormat::SRGB8_A8).build(engine_);
        if (!texture) return nullptr;
        const size_t row=size_t(w)*4;
        auto pixels=std::make_unique<uint8_t[]>(row*h);
        for (size_t y=0;y<h;++y)
            std::copy_n(static_cast<const uint8_t*>(surface->pixels)+y*surface->pitch,row,pixels.get()+y*row);
        texture->setImage(engine_,0,Texture::PixelBufferDescriptor(pixels.release(),row*h,
            Texture::Format::RGBA,Texture::Type::UBYTE,
            [](void* address,size_t,void*){delete[] static_cast<uint8_t*>(address);}));
        return texture;
    }
    static int index(const Model& m, std::string_view wanted) {
        for (size_t i = 0; i < m.animator->getAnimationCount(); ++i) {
            const auto* name = m.animator->getAnimationName(i);
            if (name && name == wanted) return int(i);
        }
        return -1;
    }
    std::optional<waterengine::vfx::Vec3> feedback_socket(const we_present_event_v2& event,
            const we_match_frame_v1& frame,const waterengine::runner::CombatFeedback& mapping) {
        // A delayed confirmation cannot turn the current live skeleton into an
        // historical hit point. A flagged world point always wins without sampling.
        if (mapping.socket.empty() || event.flags&WE_PRESENT_EVENT_HAS_POSITION ||
            (frame.tick!=event.tick && uint64_t(frame.tick)!=uint64_t(event.tick)+1)) return std::nullopt;
        const auto seat=mapping.source_socket ? event.source : event.target;
        if (!seat || seat>actors_.size() || !actors_[seat-1].asset) return std::nullopt;
        auto* asset=actors_[seat-1].asset;
        utils::Entity node;
        auto& manager=engine_.getTransformManager();
        if (asset->getEntitiesByName(mapping.socket.c_str(),nullptr,0)!=1 ||
            asset->getEntitiesByName(mapping.socket.c_str(),&node,1)!=1 || !manager.hasComponent(node)) {
            if (reported_missing_.insert("effect_socket:"+mapping.socket).second)
                std::cerr << "RUNNER_VFX_SOCKET_UNAVAILABLE name=" << mapping.socket << '\n';
            return std::nullopt;
        }
        const auto p=manager.getWorldTransform(manager.getInstance(node))[3];
        return waterengine::vfx::Vec3{p.x,p.y,p.z};
    }
    void add_effect_light(const ScriptEffect& effect,float age,float gain,bool reduced) {
        if(!effect.kind->local_light)return;
        const auto& local=*effect.kind->local_light;
        const auto col=rgb(local.rgb);
        const auto strength=waterengine::vfx::fx_gain(age,
            .01f*local.intensity_percent*gain*effect.scale,.01f*local.reduced_percent,reduced);
        fx_lights_pending_.submit({effect.position,{col.x,col.y,col.z},.01f*local.radius_cm,strength});
    }
    void sync_effect_lights() {
        if(!vfx_light_rig_.sync(fx_lights_pending_.active()))return;
        vfx_light_rig_.bind(level_.asset);
        for(const auto& a:actors_)vfx_light_rig_.bind(a.asset);
        for(const auto& a:attachments_)vfx_light_rig_.bind(a.asset);
        for(const auto& [id,m]:script_scene_models_)if(m.instance)vfx_light_rig_.bind(m.instance->instance);
    }
    template<class Visit> void visit_effects(uint64_t now,Visit visit) const {
        for (const auto& item : script_effects_)
            if (item.kind && now>=item.started && now-item.started<uint64_t(item.kind->life_ticks))
                visit(item,float(now-item.started)/item.kind->life_ticks);
    }
    static float sample_effect_curve(const Effect& kind,bool alpha,float t) {
        const auto& c=alpha ? kind.alpha_curve : kind.scale_curve;
        t=std::clamp(t,0.f,1.f);
        if(c.empty()) return alpha ? kind.alpha_start+(kind.alpha_end-kind.alpha_start)*t
                                   : kind.scale_start+(kind.scale_end-kind.scale_start)*t;
        const float pos=t*float(c.size()-1);
        const size_t i=std::min<size_t>(size_t(pos),c.size()-2);
        const float f=std::clamp(pos-float(i),0.f,1.f);
        return (float(c[i])+(float(c[i+1])-float(c[i]))*f)*.01f;
    }
    waterengine::vfx::VfxDrawItem effect_draw_kind(const Effect& kind,waterengine::vfx::Vec3 base,
                                                   float yaw,float age) const {
        namespace vf = waterengine::vfx;
        vf::VfxDrawItem item{};
        item.soft_depth_m=.01f*kind.soft_depth_cm;
        const float t=std::clamp(age,0.f,1.f);
        const auto c=rgb(kind.rgb), c1=rgb(kind.rgb_end);
        const float cr=c.x+(c1.x-c.x)*t, cg=c.y+(c1.y-c.y)*t, cb=c.z+(c1.z-c.z)*t;
        const float seconds=t*float(kind.life_ticks)/60.f;
        vf::Vec3 pos{base.x+float(kind.velocity_cm[0])*.01f*seconds,
                     base.y+float(kind.velocity_cm[1])*.01f*seconds+t*float(kind.rise_cm)*.01f,
                     base.z+float(kind.velocity_cm[2])*.01f*seconds};
        if (kind.shape==Effect::Shape::sprite) {
            // W4: textured sprite layer with scale/alpha curves + horizontal
            // atlas flipbook (frames 1..8). `stretch` turns velocity into a
            // 3D ribbon oriented along the burst direction.
            const float size=kind.size_cm*.01f*sample_effect_curve(kind,false,t);
            item.position=pos;
            item.color={cr,cg,cb,sample_effect_curve(kind,true,t)};
            item.scale={size,size,1.f};
            item.euler_rad.y=yaw;
            item.emissive={cr*.70f,cg*.70f,cb*.70f};
            const int frames=std::max(1,kind.frames);
            const int frame_ticks=kind.frame_ticks>0 ? kind.frame_ticks
                : std::max(1,kind.life_ticks/frames);
            const int frame=std::clamp(int(t*float(kind.life_ticks)/float(frame_ticks)),0,frames-1);
            item.uv_scale_x=1.0f/float(frames);
            item.uv_offset_x=float(frame)/float(frames);
            if (const auto it=effect_texture_slots_.find(&kind); it!=effect_texture_slots_.end())
                item.texture_slot=it->second;
            const float vx=float(kind.velocity_cm[0]),vy=float(kind.velocity_cm[1]),vz=float(kind.velocity_cm[2]);
            const float vmag=std::sqrt(vx*vx+vy*vy+vz*vz);
            if(kind.stretch && (vmag>0.01f || yaw!=0.f)) {
                const vf::Vec3 dir=vmag>0.01f ? vf::Vec3{vx/vmag,vy/vmag,vz/vmag}
                                               : vf::Vec3{std::cos(yaw),0.f,std::sin(yaw)};
                const float len=size*1.35f,width=size*.55f;
                item.primitive=vf::PrimitiveKind::Trail;
                item.shape=vf::MeshShape::Quad;
                item.direction=dir;
                item.length=len;
                item.position={pos.x-dir.x*len*.5f,pos.y-dir.y*len*.5f,pos.z-dir.z*len*.5f};
                item.scale={len,width,1.f};
                item.blend=kind.additive ? vf::BlendMode::Additive : vf::BlendMode::Alpha;
                item.falloff=vf::FalloffMode::None;
            } else {
                item.primitive=vf::PrimitiveKind::Billboard;
                item.shape=vf::MeshShape::Quad;
                item.blend=kind.additive ? vf::BlendMode::Additive : vf::BlendMode::Alpha;
                item.falloff=vf::FalloffMode::None;
            }
            return item;
        }
        const auto size=kind.size_cm*.01f*(.70f+t*.65f);
        const bool spark=kind.shape==Effect::Shape::spark ||
                         kind.shape==Effect::Shape::impact_burst ||
                         kind.shape==Effect::Shape::spark_spray ||
                         kind.shape==Effect::Shape::fragment_spray;
        item.primitive=spark ? vf::PrimitiveKind::Billboard : vf::PrimitiveKind::Mesh;
        item.shape=kind.shape==Effect::Shape::ring ? vf::MeshShape::Ring :
            kind.shape==Effect::Shape::slash_triple ? vf::MeshShape::SlashTriple : vf::MeshShape::Crescent;
        item.blend=vf::BlendMode::Additive;
        item.falloff=spark ? vf::FalloffMode::Radial : vf::FalloffMode::RingBand;
        item.position=pos;
        item.color={cr,cg,cb,(1-t)*.86f};
        item.scale={size,size,size};
        item.euler_rad.y=yaw;
        item.emissive={cr*.72f,cg*.72f,cb*.72f};
        return item;
    }
    waterengine::vfx::VfxDrawItem effect_draw_item(const ScriptEffect& effect,float age) const {
        auto base=effect.position;
        const float drift=effect.drift_m*age*(2.f-age);
        base.x+=drift*std::cos(effect.yaw);base.z+=drift*std::sin(effect.yaw);
        auto d=effect_draw_kind(*effect.kind,base,effect.yaw,age);
        d.scale.x*=effect.scale; d.scale.y*=effect.scale; d.scale.z*=effect.scale;
        return d;
    }
    template<size_t N>
    void append_effect_children(std::array<waterengine::vfx::VfxDrawItem,N>& items,size_t& n,
                                const Effect& parent,waterengine::vfx::Vec3 base,float yaw,
                                float elapsed_ticks,int depth) const {
        if(depth>3) return;
        const float cs=std::cos(yaw),sn=std::sin(yaw);
        for(const auto& layer:parent.layers) {
            if(n>=N) return;
            const auto it=manifest_.effects.find(layer.effect);
            if(it==manifest_.effects.end()) continue;
            const float child_age=(elapsed_ticks-float(layer.delay_ticks))/float(it->second.life_ticks);
            if(child_age<0.f || child_age>=1.f) continue;
            const auto& o=layer.offset_cm;
            const waterengine::vfx::Vec3 pos{base.x+.01f*(cs*float(o[0])+sn*float(o[2])),
                base.y+.01f*float(o[1]),base.z+.01f*(cs*float(o[2])-sn*float(o[0]))};
            auto d=effect_draw_kind(it->second,pos,yaw+float(layer.yaw_degrees)*.0174532925f,child_age);
            const float sc=float(layer.scale_percent)*.01f;
            d.scale.x*=sc; d.scale.y*=sc; d.scale.z*=sc;
            d.color.a*=float(layer.opacity_percent)*.01f;
            if(d.color.a>0.f) items[n++]=d;
            const float child_ticks=elapsed_ticks-float(layer.delay_ticks);
            if(!it->second.layers.empty())
                append_effect_children(items,n,it->second,pos,yaw+float(layer.yaw_degrees)*.0174532925f,
                                       child_ticks,depth+1);
        }
    }
    static constexpr unsigned spark_sprays_per_frame=2, spark_streaks=7;
    template<size_t N>
    void append_effect(std::array<waterengine::vfx::VfxDrawItem,N>& items,size_t& n,
                       unsigned& spray_count,const ScriptEffect& effect,float age) const {
        if(n>=N)return;
        if(!effect.kind->layers.empty())
            append_effect_children(items,n,*effect.kind,effect.position,effect.yaw,
                                   age*float(effect.kind->life_ticks),1);
        if(n>=N)return;
        auto core=effect_draw_item(effect,age);
        if(effect.kind->shape==Effect::Shape::fragment_spray) {
            if (spray_count>=spark_sprays_per_frame) return;
            ++spray_count;
            constexpr std::array<float,5> bend{-.77f,.29f,1.26f,-.36f,.84f};
            constexpr std::array<float,5> toss{.34f,.20f,.44f,.19f,.28f};
            const float size=effect.kind->size_cm*.01f*effect.scale;
            const auto tint=rgb(effect.kind->rgb);
            const float travel=age*(1.7f-.7f*age);
            for(unsigned i=0;i<bend.size()&&n<N;++i) {
                auto chip=core;
                const float yaw=effect.yaw+bend[i];
                const float dist=size*(.08f+travel*(.44f+.12f*i));
                chip.position={effect.position.x+std::cos(yaw)*dist,
                    effect.position.y+.035f+size*std::max(.0f,toss[i]*travel-.27f*age*age),
                    effect.position.z+std::sin(yaw)*dist};
                const float sc=size*(.044f+.012f*float(i%3));
                const float k=.76f+.052f*float(i);
                chip.scale={sc,sc*(.57f+.125f*float(i%2)),1.f};
                chip.euler_rad={0.f,0.f,bend[i]+(.7f+.33f*i)*age};
                chip.blend=waterengine::vfx::BlendMode::Alpha;
                chip.falloff=waterengine::vfx::FalloffMode::None;
                chip.color={tint.x*k,tint.y*k,tint.z*k,.93f*(1.f-age*age)};
                chip.emissive={0.f,0.f,0.f};
                items[n++]=chip;
            }
            return;
        }
        if(effect.kind->shape==Effect::Shape::spark_spray) {
            if (spray_count>=spark_sprays_per_frame) return;
            ++spray_count;
            const float size=effect.kind->size_cm*.01f*effect.scale;
            const float u=1.f-age,spread=1.f-u*u;
            const auto tint=rgb(effect.kind->rgb);
            if(age<.34f) {
                auto flash=core;
                flash.scale={size*(.42f+.15f*age),size*(.42f+.15f*age),1.f};
                flash.color={1.f,.97f,.87f,.96f*(1.f-age/.34f)};
                flash.emissive={1.f,.82f,.57f};
                items[n++]=flash;
            }
            // Deterministic, bounded ballistic-looking flecks in world space.
            // No emitter, extra lights or repeated hit claims. Spread is a pure
            // function of visual time; a frozen action cannot add a second burst.
            constexpr std::array<float,spark_streaks> bearing{-2.59f,-1.55f,-.69f,.39f,.96f,1.95f,2.89f};
            constexpr std::array<float,spark_streaks> height{.52f,.78f,.30f,.57f,.90f,.36f,.13f};
            for(unsigned i=0;i<spark_streaks && n<N;++i) {
                auto ray=core;
                const float dir=bearing[i]+effect.yaw;
                const float reach=size*spread*(.48f+.075f*float(i));
                const float up=height[i]*spread-.38f*age*age;
                ray.position={effect.position.x+std::cos(dir)*reach,
                    effect.position.y+size*up+effect.kind->rise_cm*.01f*age,
                    effect.position.z+std::sin(dir)*reach};
                const float fall=u*(.75f+.25f*u);
                ray.scale={size*(.30f-.17f*age)*(i%2 ? .72f:1.f),
                           size*(.042f-.026f*age),1.f};
                ray.euler_rad.y=0.f;
                ray.euler_rad.z=(i<3 ? -1.f:1.f)*(.24f+.84f*height[i]);
                ray.color={.72f+.28f*tint.x,.31f+.69f*tint.y,.12f+.88f*tint.z,fall};
                ray.emissive={ray.color.r*.91f,ray.color.g*.87f,ray.color.b*.80f};
                items[n++]=ray;
            }
            return;
        }
        if(effect.kind->shape!=Effect::Shape::impact_burst){items[n++]=core;return;}
        const auto size=core.scale.x;
        // Hot center holding a short physical-looking streak, photographed like 2D fighting FX.
        // These sprites are visual only; the existing confirmed contact creates just one event.
        core.scale={size*.49f,size*.49f,1.f};
        core.color={1.f,.95f,.78f,(1.f-age)*.94f};
        core.emissive={.93f,.77f,.46f};
        items[n++]=core;
        if(age>.72f)return;
        for(size_t i=0;i<3 && n<N;++i){
            auto ray=core;
            ray.scale={size*(i==0?1.83f:1.13f),size*(i==0?.105f:.068f),1.f};
            ray.euler_rad.y=0.f;
            ray.euler_rad.z=(i==0?-.49f:i==1?.63f:1.65f)+effect.yaw*.20f;
            const auto c=rgb(effect.kind->rgb);
            ray.color={.62f+.38f*c.x,.50f+.50f*c.y,.34f+.66f*c.z,(1.f-age/.73f)*.94f};
            ray.emissive={ray.color.r*.8f,ray.color.g*.8f,ray.color.b*.8f};
            items[n++]=ray;
        }
    }
    bool enqueue_effect(const Effect& effect,waterengine::vfx::Vec3 position,float yaw,uint64_t now,float scale=1.f,float drift_m=0.f) {
        auto free=std::find_if(script_effects_.begin(),script_effects_.end(),[&](const auto& item) {
            return !item.kind || (now>=item.started && now-item.started>=uint64_t(item.kind->life_ticks));
        });
        if (free==script_effects_.end()) {
            if (!reported_vfx_limit_) std::cerr << "RUNNER_VFX_DROPPED max_active=32\n";
            reported_vfx_limit_=true;
            return false;
        }
        *free={position,&effect,now,yaw,scale,drift_m};
        return true;
    }
    static float sample(const Playback& p, float duration, float age) noexcept {
        const float low = duration * p.start, range = duration * (p.finish-p.start);
        if (range <= 0) return low;
        const float cursor = age*p.speed;
        return low + (p.loop ? std::fmod(cursor,range) : std::min(cursor,range));
    }
    static void set_clip(Model& m, int clip, uint64_t tick, const Playback& playback, bool restart=false) {
        if (clip == m.clip && playback == m.playback) {
            if (restart) { m.start = tick; m.previous_clip = -1; }
            return;
        }
        m.previous_clip = m.clip;
        m.previous_start = m.start;
        m.previous_playback = m.playback;
        m.playback = playback;
        m.clip = clip;
        m.start = tick;
        m.fade_ms = playback.fade_ms;
    }
    static filament::math::float3 rgb(uint32_t value) {
        return {float(value>>16&255)/255.f,float(value>>8&255)/255.f,float(value&255)/255.f};
    }
    void start_world_gpu_epoch() noexcept {
        world_gpu_epoch_ns_=std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    void apply_world_render(const waterengine::runner::SceneEnvironment* e) {
        using namespace waterengine::runner;
        world_render_=e ? e->world_render : SceneWorldRender{};
        if (world_budget_.reflection_tier()!=0) view_.clearFrameHistory(engine_);
        world_budget_.reset(100,100,0,0);
        world_width_=world_height_=0; // scene-local; exclude preceding scene's samples
        set_world_scale(world_render_.scale_percent,world_render_.upscaler);
    }
    void set_world_scale(int percent, waterengine::runner::SceneUpscaler upscaler) {
        const bool scaled=percent<100;
        const bool fsr=scaled && upscaler==waterengine::runner::SceneUpscaler::fsr1 &&
            view_.getAntiAliasing()!=View::AntiAliasing::FXAA;
        if (world_scale_percent_==percent && world_fsr_==fsr) return;
        world_scale_percent_=percent;
        world_fsr_=fsr;
        view_.setDithering(world_dithering_ && !world_fsr_ ? Dithering::TEMPORAL : Dithering::NONE);
        View::DynamicResolutionOptions o{};
        const float scale=percent*.01f;
        o.enabled=scaled;
        o.homogeneousScaling=true;
        o.minScale=o.maxScale={scale,scale}; // fixed policy, not auto based on CPU/present
        o.quality=fsr ? QualityLevel::HIGH : QualityLevel::LOW;
        o.sharpness=fsr ? .35f : 0.f;
        view_.setDynamicResolutionOptions(o);
        // A different scale/filter invalidates TAA and SSR history on this View.
        view_.clearFrameHistory(engine_);
    }
    void set_environment(const waterengine::runner::SceneEnvironment* e) {
        using namespace filament::math;
        if (e == environment_) return;
        if (environment_ && environment_->effects && environment_->effects->motion_blur.objects) {
            screen_vfx_.clear_object_exposure();
            exposure_count_=0;
        }
        if(day_frame_) {
            day_frame_.reset();
            weather_backdrop_.enable(false);celestial_backdrop_.enable(false);
            environment_fx_.cycle_sky(false);
            view_.setMaterialGlobal(1,{0.f,0.f,0.f,1.f});
            view_.setMaterialGlobal(2,{0.f,0.f,0.f,1.f});
        }
        cycle_sky_running_=false;
        cycle_reported_rain_=false;
        if (environment_ && environment_->effects && environment_->effects->gpu_debris.emission.enabled)
            gpu_debris_.reset();
        if(celestial_texture_){
            celestial_backdrop_.enable(false);
            engine_.destroy(celestial_texture_);
            celestial_texture_=nullptr;
        }
        if(e && e->panorama_cycle && celestial_backdrop_ready_){
            celestial_texture_=environment_detail::load_radiance(engine_,e->panorama_cycle->sky,false);
            if(!celestial_texture_)std::cerr<<"RUNNER_PANORAMA_FALLBACK reason=cubemap_unavailable\n";
        }
        if (!environment_fx_.apply(e)) fail("could not apply project sky or fog");
        // Detach probe samplers from the old level before the old textures die.
        if (pbr_provider_ && level_.asset && level_.asset->getInstance())
            pbr_provider_->configure_box_probes(*level_.asset->getInstance(),{});
        reported_box_coats_=false;
        if (!scene_lights_.apply(e)) fail("could not apply PBR scene lights");
        if (verify_visuals_ && e && e->radiance) std::cout << "RUNNER_SCENE_RADIANCE sky="
            << (!e->radiance->sky.empty()) << " reflections="
            << (!e->radiance->reflections.empty() && e->radiance->reflection_intensity_lux>0)
            << " specular_lux=" << e->radiance->reflection_intensity_lux << '\n';
        environment_ = e;
        weather_index_=-1;weather_flashing_=false;weather_embers_=0.f;
        weather_sample_={};weather_sampled_=false;
        reported_water_=false; reported_water_reflection_=false; reported_water_depth_=false;
        reported_water_optics_=false; reported_water_medium_=false;
        if (!e || !e->water) {
            water_.set_enabled(false);
            for(auto& extra:extra_waters_)if(extra)extra->set_enabled(false);
        }
        if (verify_visuals_) std::cout << "RUNNER_ATMOSPHERE sky=" << bool(e && e->sky_gradient)
            << " fog_start_cm=" << (e && e->distance_fog ? e->distance_fog->start_cm : -1)
            << " fog_end_cm=" << (e && e->distance_fog ? e->distance_fog->end_cm : -1) << '\n';
        environment_ = e;
        scene_antialiasing(e && e->effects &&
            e->effects->antialiasing==waterengine::runner::SceneAntialiasing::fxaa);
        apply_world_render(e);
        rebuild_grade();
        apply_view_effects(e);
        apply_screen_vignette();
        if (!e) {
            if (provider_) provider_->setLighting(normalize(float3{.48f,.72f,.55f}),{.66f,.60f,.74f},{1,1,1});
            return;
        }
        const auto yaw = e->key_yaw_degrees*.01745329252f, el = e->key_elevation_degrees*.01745329252f;
        const auto dir = float3{std::sin(yaw)*std::cos(el),std::sin(el),std::cos(yaw)*std::cos(el)};
        provider_->setLighting(dir,rgb(e->fill_rgb),rgb(e->key_rgb));
        if (verify_visuals_) std::cout << "RUNNER_ENVIRONMENT exposure_ev=" << e->exposure_tenths_ev*.1f
                                       << " key_yaw=" << e->key_yaw_degrees
                                       << " tonemap=" << waterengine::runner::scene_tonemap_name(e->tonemap) << '\n';
        if (verify_visuals_ && e->minute_of_day>=0)
            std::cout << "RUNNER_TIME_OF_DAY minute=" << e->minute_of_day << '\n';
    }
    // Full-screen exposure/contrast/saturation/color-filter via Filament ColorGrading.
    // Neutral weight 0 keeps the exact environment grade (old projects unchanged).
    void rebuild_grade() {
        if (grade_) { engine_.destroy(grade_); grade_ = nullptr; }
        const auto& sfx = screen_fx_;
        const bool fx_on = sfx.active && sfx.weight > 0.0001f;
        if (!environment_ && !fx_on) {
            view_.setPostProcessingEnabled(false);
            view_.setColorGrading(nullptr);
            return;
        }
        const float w = fx_on ? sfx.weight : 0.0f;
        const float base_exposure = environment_ ? environment_->exposure_tenths_ev * .1f : 0.0f;
        const float base_contrast = environment_ ? environment_->contrast_percent * .01f : 1.0f;
        const float base_saturation = environment_ ? environment_->saturation_percent * .01f : 1.0f;
        const float exposure = base_exposure + sfx.exposure * w;
        const float contrast = base_contrast * (1.0f + (sfx.contrast - 1.0f) * w);
        const float saturation = base_saturation * (1.0f + (sfx.saturation - 1.0f) * w);
        const float fr = 1.0f + (sfx.filter_r - 1.0f) * w;
        const float fg = 1.0f + (sfx.filter_g - 1.0f) * w;
        const float fb = 1.0f + (sfx.filter_b - 1.0f) * w;
        using namespace filament::math;
        const auto build_grade = [&](const ToneMapper& tone) {
            auto builder = ColorGrading::Builder().toneMapper(&tone).exposure(exposure)
                .contrast(contrast).saturation(saturation);
            if (std::abs(fr - 1.f) > 1e-4f || std::abs(fg - 1.f) > 1e-4f || std::abs(fb - 1.f) > 1e-4f)
                builder.channelMixer(float3{fr, 0.f, 0.f}, float3{0.f, fg, 0.f}, float3{0.f, 0.f, fb});
            grade_ = builder.build(engine_);
        };
        using Tone = waterengine::runner::SceneToneMapper;
        const Tone tone_kind = environment_ ? environment_->tonemap : Tone::aces;
        switch (tone_kind) {
            case Tone::agx: { AgxToneMapper tone(AgxToneMapper::AgxLook::NONE); build_grade(tone); break; }
            case Tone::filmic: { FilmicToneMapper tone; build_grade(tone); break; }
            case Tone::pbr_neutral: { PBRNeutralToneMapper tone; build_grade(tone); break; }
            default: { ACESToneMapper tone; build_grade(tone); break; }
        }
        view_.setPostProcessingEnabled(true);
        view_.setColorGrading(grade_);
    }
    void apply_screen_vignette() {
        if (!(screen_fx_.active && screen_fx_.weight > 0.0001f && screen_fx_.vignette > 0.f)) return;
        View::VignetteOptions v{};
        v.enabled = true;
        v.midPoint = 0.42f;
        v.feather = 0.55f;
        v.roundness = 0.5f;
        view_.setVignetteOptions(v);
    }
    bool screen_fx_active() const {
        return screen_fx_.active && screen_fx_.weight > 0.0001f &&
            (screen_fx_.exposure != 0.f || screen_fx_.contrast != 1.f || screen_fx_.saturation != 1.f ||
             screen_fx_.filter_r != 1.f || screen_fx_.filter_g != 1.f || screen_fx_.filter_b != 1.f);
    }
    void apply_screen_fx(const waterengine::script::ScreenFxState& next) {
        if (next == screen_fx_) return;
        screen_fx_ = next;
        rebuild_grade();
        if (environment_) apply_view_effects(environment_);
        apply_screen_vignette();
        if (verify_visuals_ && screen_fx_.active) {
            std::cout << "RUNNER_SCREEN_FX weight=" << screen_fx_.weight
                      << " exposure=" << screen_fx_.exposure
                      << " contrast=" << screen_fx_.contrast
                      << " saturation=" << screen_fx_.saturation
                      << " filter=" << screen_fx_.filter_r << "," << screen_fx_.filter_g << "," << screen_fx_.filter_b
                      << " vignette=" << screen_fx_.vignette
                      << " chromatic=" << screen_fx_.chromatic
                      << " lens=" << screen_fx_.lens_distortion
                      << " grain=" << screen_fx_.grain
                      << " flash_alpha=" << screen_fx_.flash_alpha << '\n';
        }
    }
    public:
    bool screen_flash(uint32_t& rgb_out, float& alpha_out) const {
        if (!screen_fx_.active || screen_fx_.weight <= 0.0001f || screen_fx_.flash_alpha <= 0.0001f) return false;
        rgb_out = screen_fx_.flash_rgb;
        alpha_out = std::clamp(screen_fx_.flash_alpha * screen_fx_.weight, 0.f, 1.f);
        return true;
    }
    private:
    // W16-a/W8: map the optional physical lens fields onto Filament DOF. Legacy
    // projects (fstop_x10 == 0) keep the exact old cocScale/maxAperture values.
    static View::DepthOfFieldOptions scene_dof_options(
            const waterengine::runner::SceneDofEffects& d, float fov_deg) {
        View::DepthOfFieldOptions dof{};
        dof.enabled = d.enabled;
        dof.cocScale = d.coc_scale_percent * .01f;
        dof.maxApertureDiameter = d.max_aperture_mm * .001f;
        dof.filter = View::DepthOfFieldOptions::Filter::MEDIAN;
        if (d.fstop_x10 > 0) {
            const float fstop = d.fstop_x10 * .1f;
            const float focal_mm = d.focal_length_mm > 0
                ? float(d.focal_length_mm)
                : 12.f / std::tan(std::clamp(fov_deg, 18.f, 90.f) * .01745329252f * .5f);
            dof.maxApertureDiameter = std::clamp(focal_mm * .001f / fstop, .001f, .2f);
        }
        if (d.ring_count > 0) {
            const auto rings = static_cast<uint8_t>(std::clamp(d.ring_count, 1, 17));
            dof.foregroundRingCount = rings;
            dof.backgroundRingCount = rings;
            dof.fastGatherRingCount = rings;
        }
        if (d.max_coc_px > 0) {
            dof.maxForegroundCOC = dof.maxBackgroundCOC = static_cast<uint16_t>(std::clamp(d.max_coc_px, 1, 32));
        }
        return dof;
    }
    SsrRayTier apply_world_ssr(int tier) {
        auto options=world_ssr_base_;
        const auto rays=budget_ssr_rays(world_ssr_author_cm_,tier);
        options.maxDistance=rays.distance_cm*.01f;
        options.stride=rays.stride_px;
        view_.setScreenSpaceReflectionsOptions(options);
        return rays;
    }
    // Screen-space quality switches are policy, not a Lua signature. A profile
    // may request defaults; an explicit environment.effects block replaces them.
    void apply_view_effects(const waterengine::runner::SceneEnvironment* e) {
        using namespace waterengine::runner;
        SceneEffects fx;
        if (profile_ == RenderProfile::studio_hero_v1) {
            fx.ao.enabled = true;
            fx.ssr.enabled = true;
            fx.ssr.max_distance_cm = 500;
            fx.taa.enabled = true;
            fx.shadows = SceneShadowType::pcss;
            fx.dithering = true;
        }
        if (e && e->effects) fx = *e->effects;
        const auto quality = [](SceneAoQuality q) {
            switch (q) {
                case SceneAoQuality::low: return QualityLevel::LOW;
                case SceneAoQuality::medium: return QualityLevel::MEDIUM;
                case SceneAoQuality::ultra: return QualityLevel::ULTRA;
                default: return QualityLevel::HIGH;
            }
        };
        View::AmbientOcclusionOptions ao{};
        ao.enabled = fx.ao.enabled;
        ao.aoType = fx.ao.type == SceneAoType::sao ? View::AmbientOcclusionOptions::AmbientOcclusionType::SAO
                                                  : View::AmbientOcclusionOptions::AmbientOcclusionType::GTAO;
        ao.radius = fx.ao.radius_cm * .01f;
        ao.intensity = fx.ao.intensity_percent * .01f;
        ao.quality = quality(fx.ao.quality);
        ao.lowPassFilter = quality(fx.ao.quality);
        ao.upsampling = fx.ao.quality == SceneAoQuality::low ? QualityLevel::LOW : QualityLevel::MEDIUM;
        const bool ao_opengl = engine_.getBackend() == Engine::Backend::OPENGL;
        const bool ao_scalar_fallback = ao.enabled && fx.ao.bent_normals &&
                fx.ao.type == SceneAoType::gtao && ao_opengl;
        // Filament 1.81.2's screen-space bent normals can extinguish metallic
        // IBL around depth edges on OpenGL. Retain scalar GTAO and its contact
        // shading, not the extra screen-driven specular cone term.
        ao.bentNormals = fx.ao.bent_normals && !ao_scalar_fallback;
        ao.resolution = 1.0f;
        view_.setAmbientOcclusionOptions(ao);
        if (verify_visuals_) std::cout << "RUNNER_AO_PATH backend=" << (ao_opengl ? "opengl" : "other")
            << " algorithm=" << (fx.ao.type == SceneAoType::gtao ? "gtao" : "sao")
            << " enabled=" << ao.enabled << " bent_requested=" << fx.ao.bent_normals
            << " bent_effective=" << (ao.enabled && ao.bentNormals)
            << " reason=" << (ao_scalar_fallback ? "opengl_gtao_scalar" : "none") << '\n';

        world_ssr_base_.enabled = fx.ssr.enabled;
        world_ssr_author_cm_ = fx.ssr.max_distance_cm;
        apply_world_ssr(world_budget_.reflection_tier());

        View::TemporalAntiAliasingOptions taa{};
        taa.enabled = fx.taa.enabled;
        taa.feedback = fx.taa.feedback_percent * .01f;
        taa.lodBias = -1.f;
        taa.sharpness = 0.f;
        view_.setTemporalAntiAliasingOptions(taa);

        const float dof_fov = cull_camera_
            ? float(cull_camera_->getFieldOfViewInDegrees(Camera::Fov::VERTICAL)) : 45.f;
        view_.setDepthOfFieldOptions(scene_dof_options(fx.dof, dof_fov));
        if (verify_visuals_ && fx.dof.enabled && fx.dof.fstop_x10 > 0) {
            std::cout << "RUNNER_LENS_DOF fstop_x10=" << fx.dof.fstop_x10
                << " focal_length_mm=" << fx.dof.focal_length_mm
                << " focus_distance_cm=" << fx.dof.focus_distance_cm
                << " focus_bias_cm=" << fx.dof.focus_bias_cm
                << " ring_count=" << fx.dof.ring_count
                << " max_coc_px=" << fx.dof.max_coc_px << '\n';
        }

        View::VignetteOptions vignette{};
        vignette.enabled = fx.vignette.enabled;
        vignette.midPoint = fx.vignette.mid_point_percent * .01f;
        vignette.feather = fx.vignette.feather_percent * .01f;
        vignette.roundness = .5f;
        view_.setVignetteOptions(vignette);

        if (fx.bloom) {
            const auto& b = *fx.bloom;
            View::BloomOptions bloom{};
            bloom.enabled = b.enabled;
            bloom.strength = b.strength_percent * .01f;
            bloom.threshold = b.threshold;
            bloom.levels = static_cast<uint8_t>(b.levels);
            bloom.quality = b.quality == SceneBloomQuality::high ? QualityLevel::HIGH :
                            b.quality == SceneBloomQuality::medium ? QualityLevel::MEDIUM : QualityLevel::LOW;
            bloom.lensFlare = b.lens_flare;
            bloom.starburst = b.starburst;
            bloom.chromaticAberration = b.chromatic_aberration_ppm * 1e-6f;
            bloom.ghostCount = static_cast<uint8_t>(b.ghost_count);
            bloom.ghostSpacing = b.ghost_spacing_percent * .01f;
            bloom.ghostThreshold = float(b.ghost_threshold);
            bloom.haloThickness = b.halo_thickness_percent * .01f;
            bloom.haloRadius = std::min(0.5f, b.halo_radius_percent * .01f);
            bloom.haloThreshold = float(b.halo_threshold);
            bloom.highlight = float(b.highlight);
            view_.setBloomOptions(bloom);
            if (verify_visuals_) std::cout << "RUNNER_HDR_POST bloom=" << bloom.enabled
                << " strength=" << bloom.strength << " levels=" << int(bloom.levels)
                << " lens_flare=" << bloom.lensFlare << " starburst=" << bloom.starburst << '\n';
        }

        // Spatial reconstruction should not sharpen a time-varying dither pattern.
        world_dithering_=fx.dithering;
        view_.setDithering(world_dithering_ && !world_fsr_ ? Dithering::TEMPORAL : Dithering::NONE);
        switch (fx.shadows) {
            case SceneShadowType::pcss: view_.setShadowType(View::ShadowType::PCSS); break;
            case SceneShadowType::vsm: view_.setShadowType(View::ShadowType::VSM); break;
            default: view_.setShadowType(View::ShadowType::PCF); break;
        }
        View::SoftShadowOptions soft{};
        soft.penumbraScale = fx.penumbra_percent * .01f;
        view_.setSoftShadowOptions(soft);
        View::VsmShadowOptions vsm{};
        vsm.mipmapping = true;
        vsm.highPrecision = true;
        view_.setVsmShadowOptions(vsm);
        if (verify_visuals_ && fx.ground_fog.enabled) {
            const auto& g = fx.ground_fog;
            std::cout << "RUNNER_GROUND_FOG ground_y_cm=" << g.ground_y_cm
                << " height_cm=" << g.height_cm << " density_percent=" << g.density_percent
                << " color_rgb=" << g.color_rgb << " noise_scale_percent=" << g.noise_scale_percent
                << " noise_speed_percent=" << g.noise_speed_percent
                << " max_distance_cm=" << g.max_distance_cm << " steps=" << g.steps
                << " top_fade_percent=" << g.top_fade_percent << '\n';
        }
        if (verify_visuals_ && fx.grade.enabled) {
            const auto& g = fx.grade;
            std::cout << "RUNNER_STAGE_GRADE temperature_percent=" << g.temperature_percent
                << " tint_percent=" << g.tint_percent
                << " contrast_percent=" << g.contrast_percent
                << " saturation_percent=" << g.saturation_percent
                << " style=" << g.style
                << " lut_strength_percent=" << g.lut_strength_percent << '\n';
        }
        if (verify_visuals_ && fx.motion_blur.enabled) {
            const auto& m = fx.motion_blur;
            std::cout << "RUNNER_MOTION_BLUR shutter_degrees=" << m.shutter_degrees
                << " samples=" << m.samples << " max_blur_px=" << m.max_blur_px << '\n';
        }
        if (verify_visuals_ && fx.threshold_bloom.enabled) {
            const auto& b = fx.threshold_bloom;
            std::cout << "RUNNER_THRESHOLD_BLOOM threshold_percent=" << b.threshold_percent
                << " knee_percent=" << b.knee_percent << " core_radius_px=" << b.core_radius_px
                << " halo_radius_px=" << b.halo_radius_px << " intensity_percent=" << b.intensity_percent
                << " halo_percent=" << b.halo_percent << '\n';
        }
        if (verify_visuals_ && fx.wind.enabled) {
            const auto& w = fx.wind;
            std::cout << "RUNNER_WIND direction_yaw_deg=" << w.direction_yaw_deg
                << " amplitude_cm=" << w.amplitude_cm << " height_cm=" << w.height_cm
                << " ground_y_cm=" << w.ground_y_cm
                << " frequency_percent=" << w.frequency_percent
                << " gust_percent=" << w.gust_percent << " profile=" << int(w.profile) << '\n';
        }
        if (verify_visuals_ && fx.ambient_particles.enabled) {
            const auto& a = fx.ambient_particles;
            std::cout << "RUNNER_AMBIENT_PARTICLES density_percent=" << a.density_percent
                << " color_rgb=" << a.color_rgb << " fall_speed_percent=" << a.fall_speed_percent
                << " size_percent=" << a.size_percent
                << " wind_follow_percent=" << a.wind_follow_percent << '\n';
        }
        if (verify_visuals_) std::cout << "RUNNER_VIEW_EFFECTS ao=" << fx.ao.enabled
            << " taa=" << fx.taa.enabled << " ssr=" << fx.ssr.enabled
            << " dof=" << fx.dof.enabled << " vignette=" << fx.vignette.enabled
            << " dithering=" << fx.dithering << " shadows=" << scene_shadow_type_name(fx.shadows)
            << " tonemap=" << (e ? scene_tonemap_name(e->tonemap) : std::string_view{"aces"}) << '\n';
    }
    float director_fraction(const DirectorCue& c) const {
        const auto age = presentation_step_-c.started;
        if (!c.data.options) {
            const auto total = uint64_t(std::max(1,(c.data.duration_ms*60+999)/1000));
            return age < total ? 1.f - float(age)/float(total) : -1.f;
        }
        const auto& o=*c.data.options;
        const auto d=uint64_t(o.duration_ticks), hold=uint64_t(o.hold_ticks);
        if (age >= std::max(uint64_t(1), d*2+hold+1)) return -1;
        float a = 1.f;
        if (d && age < d) a = float(age)/float(d);
        else if (d && age > d+hold) a = 1.f-float(age-d-hold)/float(d);
        if (o.easing == waterengine::script::CameraCueOptions::Easing::smoothstep) a = a*a*(3-2*a);
        return a;
    }
    waterengine::runner::CameraPoint runner_actor_anchor(const we_match_frame_v1& frame,size_t seat,double height) const {
        using waterengine::runner::effect_units_per_meter;
        return {double(frame.x[seat])/effect_units_per_meter,height+actors_[seat].elevation,
                double(frame.z[seat])/effect_units_per_meter};
    }
    double overlay_age_ms() const { return double(presentation_step_ - camera_overlay_start_) * 1000.0 / 60.0; }
    void output_camera(Camera& camera, filament::math::double3 eye, filament::math::double3 focus,
                       double fov, double aspect,std::optional<filament::math::double3> rig_up={},double near_clip=.05,
                       double far_clip=400.) {
        cull_camera_=&camera;
        using namespace filament::math;
        if (director_) {
            const auto a=director_fraction(*director_);
            if (a < 0) director_.reset();
            else {
                const auto& data=director_->data;
                if (data.options) {
                    const auto& o=*data.options;
                    const bool absolute=o.mode==waterengine::script::CameraCueOptions::Mode::absolute;
                    if (o.eye) { const auto t=double3{o.eye->x,o.eye->y,o.eye->z}; eye += (absolute ? t-eye : t)*a; }
                    if (o.target) { const auto t=double3{o.target->x,o.target->y,o.target->z}; focus += (absolute ? t-focus : t)*a; }
                    if (o.fov_deg) fov += (absolute ? double(*o.fov_deg)-fov : double(*o.fov_deg))*a;
                }
                fov += double(data.fov_delta_deg)*a;
                const auto life=double(presentation_step_);
                const auto shake=double(data.shake_intensity)*.037*a;
                eye.x += std::sin(life*2.7)*shake;
                eye.y += std::cos(life*1.8)*shake*.65;
            }
        }
        if (camera_overlay_.active) {
            // Layered overlay: independent from the director cue, so an absolute
            // shot and hit shake/FOV pulse can coexist without overwriting each other.
            const double age_ms = overlay_age_ms();
            const auto envelope = [&](uint32_t duration_ms, double value) {
                if (duration_ms == 0 || value == 0.0) return 0.0;
                if (age_ms >= double(duration_ms)) return 0.0;
                double a = 1.0 - age_ms / double(duration_ms);
                if (camera_overlay_.smoothstep) a = a * a * (3.0 - 2.0 * a);
                return value * a;
            };
            const double shake = envelope(camera_overlay_.shake_ms, double(camera_overlay_.shake_intensity)) * .037;
            const double life = double(presentation_step_);
            eye.x += std::sin(life * 2.7) * shake;
            eye.y += std::cos(life * 1.8) * shake * .65;
            eye.z += std::sin(life * 2.1 + 1.3) * shake * .35;
            fov += envelope(camera_overlay_.fov_ms, double(camera_overlay_.fov_delta_deg));
        }
        if (preview_mode_ && staged_preview_) {
            if (preview_hidden_ && preview_shot_last_) {
                const auto& shot=*preview_shot_last_;
                eye=shot.eye; focus=shot.focus; fov=shot.fov;
            } else if (preview_shot_start_) {
                double a=std::clamp(double(SDL_GetTicksNS()-preview_shot_start_ns_)/120'000'000.,0.,1.);
                a=a*a*(3.-2.*a);
                const auto& shot=*preview_shot_start_;
                eye=shot.eye+(eye-shot.eye)*a;
                focus=shot.focus+(focus-shot.focus)*a;
                fov=shot.fov+(fov-shot.fov)*a;
                if (a>=1.) preview_shot_start_.reset();
            }
            preview_shot_last_=PreviewShot{eye,focus,fov};
        }
        if (length(eye-focus)<.1) eye.z += .12;
        const auto axis=normalize(eye-focus);
        presented_eye_=eye;
        const auto draw_up=rig_up && std::abs(dot(axis,*rig_up))<.99 ? *rig_up
            : std::abs(axis.y)>.99 ? double3{0,0,1} : double3{0,1,0};
        camera.lookAt(eye,focus,draw_up);
        camera.setProjection(std::clamp(fov,18.,90.),aspect,near_clip,far_clip,Camera::Fov::VERTICAL);
        // W16-a/W8: physical DOF is evaluated per frame because the focal length
        // (when omitted) is derived from the actual authored FOV and the auto
        // focus plane tracks the current look-at target distance. A camera cue
        // may carry its own lens (focal length / f-stop / focus / shutter) so
        // WEShow.sample_camera tracks can drive real-time optics; absent cue
        // fields keep the environment baseline untouched.
        using CueMode = waterengine::script::CameraCueOptions::Mode;
        using SceneDof = waterengine::runner::SceneDofEffects;
        const SceneDof* env_d = environment_ && environment_->effects &&
            environment_->effects->dof.enabled ? &environment_->effects->dof : nullptr;
        const waterengine::script::CameraCueOptions* cue = nullptr;
        float cue_a = 0.f;
        if (director_ && director_->data.options) {
            const float a = director_fraction(*director_);
            if (a >= 0) { cue = &*director_->data.options; cue_a = a; }
        }
        const bool cue_abs = cue && cue->mode == CueMode::absolute;
        const float vfov = float(std::clamp(fov, 18., 90.));
        const double auto_focus = length(focus - eye) + (env_d ? double(env_d->focus_bias_cm) * .01 : 0.0);
        float eff_fstop = env_d ? env_d->fstop_x10 * .1f : 0.f;
        int eff_focal_mm = env_d ? env_d->focal_length_mm : 0;
        double eff_focus_m = env_d && env_d->focus_distance_cm > 0
            ? double(env_d->focus_distance_cm) * .01 : auto_focus;
        const auto* theater=cinema_sample_?&cinema_sample_->camera:nullptr;
        if(theater){
            eff_fstop=cinema_sample_->enabled_lens?theater->fstop:0.f;
            eff_focal_mm=int(std::lround(theater->focal_mm));
            auto world_camera=*theater;
            world_camera.eye={float(eye.x),float(eye.y),float(eye.z)};
            world_camera.target={float(focus.x),float(focus.y),float(focus.z)};
            eff_focus_m=cinema_focus_world_?
                waterengine::runner::cinema::focus_from_point(world_camera,*cinema_focus_world_):theater->focus_m;
        }
        if (cue && cue->fstop) {
            eff_fstop = cue_abs ? eff_fstop + (*cue->fstop - eff_fstop) * cue_a
                                : eff_fstop + *cue->fstop * cue_a;
        }
        if (cue && cue->focal_length_mm) {
            const float derived = 12.f / std::tan(vfov * .01745329252f * .5f);
            const float base_focal = eff_focal_mm > 0 ? float(eff_focal_mm) : derived;
            const float blended = cue_abs ? base_focal + (*cue->focal_length_mm - base_focal) * cue_a
                                          : base_focal + *cue->focal_length_mm * cue_a;
            eff_focal_mm = int(std::lround(std::clamp(blended, 1.f, 300.f)));
        } else if (cue && cue->fstop) {
            eff_focal_mm = 0; // derive from the effective vertical FOV
        }
        if (cue && cue->focus_distance_m) {
            const double target = *cue->focus_distance_m;
            eff_focus_m = cue_abs ? eff_focus_m + (target - eff_focus_m) * cue_a
                                  : eff_focus_m + target * cue_a;
        }
        const bool physical = eff_fstop >= 0.8f;
        const bool cue_focus = cue && cue->focus_distance_m && (env_d || physical);
        // Filament clamps ISO to >=10. Dim through shutter time, brighten
        // through ISO, maintaining aperture for DOF and a common EV=0 baseline.
        const auto cinema_exposure=[&](float aperture,float shutter){

            const float ev=std::clamp((theater?theater->exposure_ev:0.f)+
                (day_frame_?day_frame_->frame.exposure_ev:0.f),-2.f,5.f);
            camera.setExposure(aperture,shutter*std::exp2(std::min(0.f,ev)),
                               10.f*std::exp2(std::max(0.f,ev)));
        };
        if (physical) {
            SceneDof eff = env_d ? *env_d : SceneDof{};
            eff.enabled = true;
            eff.fstop_x10 = std::clamp(int(std::lround(eff_fstop * 10.f)), 8, 320);
            eff.focal_length_mm = eff_focal_mm;
            view_.setDepthOfFieldOptions(scene_dof_options(eff, vfov));
            const float fstop = eff.fstop_x10 * .1f;
            const float shutter = std::clamp(0.0003125f * fstop * fstop, 1.f / 25000.f, 60.f);
            cinema_exposure(fstop,shutter);
            physical_dof_applied_ = true;
            const double focus_m = theater || (cue && cue->focus_distance_m) ? eff_focus_m
                : (env_d && env_d->focus_distance_cm > 0 ? double(env_d->focus_distance_cm) * .01 : auto_focus);
            camera.setFocusDistance(float(std::clamp(focus_m, near_clip + .001, 399.0)));
            if (verify_visuals_) {
                static int lens_dof_logs = 0;
                if (lens_dof_logs++ < 3) {
                    const float focal = eff.focal_length_mm > 0 ? float(eff.focal_length_mm)
                        : 12.f / std::tan(vfov * .01745329252f * .5f);
                    if (cue && (cue->fstop || cue->focal_length_mm)) {
                        std::cout << "RUNNER_CAMERA_CUE_LENS focal_length_mm=" << focal
                            << " fstop=" << eff.fstop_x10 * .1f
                            << " focus_m=" << camera.getFocusDistance()
                            << " shutter_degrees="
                            << (cue->shutter_degrees ? *cue->shutter_degrees : -1.f) << '\n';
                    }
                    std::cout << "RUNNER_LENS_DOF_EVAL focal_mm=" << focal
                        << " fstop=" << eff.fstop_x10 * .1f
                        << " aperture_mm=" << focal / (eff.fstop_x10 * .1f)
                        << " focus_m=" << camera.getFocusDistance()
                        << " camera_focal_m=" << camera.getFocalLength()
                        << " camera_aperture=" << camera.getAperture() << '\n';
                }
            }
        } else {
            if(theater) {
                view_.setDepthOfFieldOptions(scene_dof_options(SceneDof{},vfov));
                // Match the physically opened shot's EV=0 before lifting/lowering light.
                cinema_exposure(5.6f,0.0003125f*5.6f*5.6f);
                camera.setFocusDistance(std::numeric_limits<float>::infinity());
                physical_dof_applied_=true; // also restores exposure when the timeline is left
                weather_exposure_applied_=bool(day_frame_);
                return;
            }
            if (physical_dof_applied_) {
                // Leaving physical DOF (or switching to a legacy lens) restores
                // the Filament camera defaults and re-applies the environment DOF
                // so no cue aperture/exposure state leaks across shots.
                camera.setExposure(16.f, 1.f / 125.f, 100.f);
                camera.setFocusDistance(std::numeric_limits<float>::infinity());
                view_.setDepthOfFieldOptions(scene_dof_options(
                    env_d ? *env_d : SceneDof{}, vfov));
                physical_dof_applied_ = false;
            }
            if (env_d && cue_focus) {
                // Cue focus on a legacy (non-physical) environment DOF.
                camera.setFocusDistance(float(std::clamp(eff_focus_m, near_clip + .001, 399.0)));
            } else if (env_d && (env_d->focus_distance_cm > 0 || env_d->focus_bias_cm != 0)) {
                const double focus_m = env_d->focus_distance_cm > 0
                    ? double(env_d->focus_distance_cm) * .01 : auto_focus;
                camera.setFocusDistance(float(std::clamp(focus_m, near_clip + .001, 399.0)));
            }
        }
        if(day_frame_ && !physical && !theater){
            const float ev=day_frame_->frame.exposure_ev;
            camera.setExposure(16.f,(1.f/125.f)*std::exp2(std::min(ev,0.f)),
                               100.f*std::exp2(std::max(ev,0.f)));
        }else if(weather_exposure_applied_ && !day_frame_ && !physical && !theater){
            camera.setExposure(16.f,1.f/125.f,100.f);
        }
        weather_exposure_applied_=bool(day_frame_);
    }
    void load_character(Model& model,const waterengine::runner::CharacterVisual& info,uint32_t seat=0) {
        load(model,info,&info.animations,seat);
        configure_actor(model,info);
    }
    void spring_update(Model& model,float dt_seconds) {
        if(model.spring.chain_count()) model.spring.update(engine_,dt_seconds);
    }
    void bind_spring_bones(Model& model,const Character& info) {
        using namespace waterengine::animation;
        auto& tm=engine_.getTransformManager();
        for(const auto& spec:info.spring_bones) {
            utils::Entity root=model.asset->getFirstEntityByName(spec.root.c_str());
            if(root.isNull()) fail("spring bone root missing: "+spec.root+" ("+path_utf8(info.model)+")");
            const auto root_inst=tm.getInstance(root);
            if(!root_inst) fail("spring bone root has no transform: "+spec.root);
            const auto root_world=tm.getWorldTransform(root_inst);
            const auto axis_n=[](const auto& c){const auto v=filament::math::float3{c.x,c.y,c.z};
                const float l=std::sqrt(v.x*v.x+v.y*v.y+v.z*v.z);
                return l>1e-6f ? v/l : filament::math::float3{0,0,0};};
            const auto root_x=axis_n(root_world[0]),root_y=axis_n(root_world[1]),root_z=axis_n(root_world[2]);
            std::vector<utils::Entity> bones;
            SpringChainConfig cfg;
            cfg.gravity={0.f,-9.81f,0.f};
            cfg.gravity_scale=float(spec.gravity_percent)*.01f;
            cfg.substeps=1;
            filament::math::float3 prev_world{root_world[3].x,root_world[3].y,root_world[3].z};
            for(const auto& name:spec.bones) {
                if(model.asset->getEntitiesByName(name.c_str(),nullptr,0)!=1)
                    fail("spring bone missing or ambiguous: "+name+" ("+path_utf8(info.model)+")");
                utils::Entity bone{};
                model.asset->getEntitiesByName(name.c_str(),&bone,1);
                const auto inst=tm.getInstance(bone);
                if(!inst) fail("spring bone has no transform: "+name);
                const auto world=tm.getWorldTransform(inst);
                const filament::math::float3 pos{world[3].x,world[3].y,world[3].z};
                const auto diff=pos-prev_world;
                const float len=std::sqrt(diff.x*diff.x+diff.y*diff.y+diff.z*diff.z);
                if(!(len>1e-4f)) fail("spring bone rest length is zero: "+name);
                const auto dir_local=filament::math::float3{
                    root_x.x*diff.x+root_x.y*diff.y+root_x.z*diff.z,
                    root_y.x*diff.x+root_y.y*diff.y+root_y.z*diff.z,
                    root_z.x*diff.x+root_z.y*diff.y+root_z.z*diff.z}/len;
                SpringBoneNodeConfig node;
                node.local_rest_direction={dir_local.x,dir_local.y,dir_local.z};
                node.bone_length=len;
                node.stiffness=float(spec.stiffness_percent)*.01f;
                node.drag=float(spec.drag_percent)*.01f;
                node.radius=float(spec.radius_cm)*.01f;
                node.max_angle_rad=spec.max_angle_degrees>0 ? float(spec.max_angle_degrees)*.0174532925f : 0.f;
                cfg.nodes.push_back(node);
                bones.push_back(bone);
                prev_world=pos;
            }
            if(!model.spring.add_chain(root,std::move(bones),std::move(cfg)))
                fail("spring bone chain rejected: "+spec.root);
        }
    }
    void configure_actor(Model& model,const Character& info) {
        if (info.camera_radius_cm) model.radius_override = *info.camera_radius_cm*.01;
        for (const auto& [slot,animation]:info.skill_animations) {
            const auto clip=index(model,animation);
            if (clip<0) fail("GLB missing skill clip "+animation+" for slot "+std::to_string(slot)+": "+path_utf8(info.model));
            model.skill_clips.emplace(slot,clip);
        }
        model.dodge_right_clip=-1;
        if (!info.dodge_right_animation.empty()) {
            model.dodge_right_clip=index(model,info.dodge_right_animation);
            if (model.dodge_right_clip<0)
                fail("GLB missing right dodge clip "+info.dodge_right_animation+": "+path_utf8(info.model));
        }
        model.motion_clips.fill(-1);
        for (size_t i=1;i<model.motion_clips.size();++i) {
            const auto& name=info.locomotion_animations[i];
            if (name.empty()) continue;
            const auto clip=index(model,name);
            if (clip<0) fail("GLB missing locomotion clip "+name+" for "+
                std::string(waterengine::runner::locomotion_keys[i])+": "+path_utf8(info.model));
            model.motion_clips[i]=clip;
        }
        for (size_t i=0;i<model.rules.size();++i) {
            model.rules[i].loop = i == WE_POSE_IDLE || i == WE_POSE_WALK;
            if (info.animation_playback[i]) model.rules[i] = *info.animation_playback[i];
        }
        bind_spring_bones(model,info);
    }
    void transform(const Model& m, filament::math::float3 translation) {
        using namespace filament::math;
        auto& tm = engine_.getTransformManager();
        tm.setTransform(tm.getInstance(m.asset->getRoot()),
            mat4f::translation(translation + float3{0,m.offset_y,0}) *
            mat4f::rotation(m.yaw + m.model_yaw, float3{0, 1, 0}) *
            mat4f::scaling(float3{m.scale, m.scale, m.scale}));
    }
    static std::vector<uint8_t> read_glb(const std::filesystem::path& file) {
        const auto path=path_utf8(file);
        std::ifstream stream(file, std::ios::binary | std::ios::ate);
        const auto size = stream ? stream.tellg() : std::streampos{};
        if (!desktop::valid_glb_size(static_cast<std::streamoff>(size))) fail("invalid GLB size: " + path);
        std::vector<uint8_t> bytes(static_cast<size_t>(size));
        stream.seekg(0);
        if (!stream.read(reinterpret_cast<char*>(bytes.data()), size) ||
            bytes[0] != 'g' || bytes[1] != 'l' || bytes[2] != 'T' || bytes[3] != 'F')
            fail("invalid GLB: " + path);
        return bytes;
    }
    void load_level_model(const waterengine::runner::LevelVisual& level) {
        const auto* light = level.environment && level.environment->pbr ? &*level.environment->pbr : nullptr;
        if (light && !pbr_loader_) {
            auto* stock=gltfio::createUbershaderProvider(&engine_,UBERARCHIVE_DEFAULT_DATA,UBERARCHIVE_DEFAULT_SIZE);
            if (!stock) fail("could not load built-in glTF PBR materials");
            pbr_provider_=std::make_unique<PbrOptics>(engine_,stock);
            pbr_loader_=gltfio::AssetLoader::create({&engine_,pbr_provider_.get(),&names_});
            if (!pbr_loader_) fail("could not initialize PBR GLB loader");
        }
        load(level_,level,nullptr,0,light?pbr_loader_:nullptr);
        if (level.camera && level.camera->occlusion && level.camera->occlusion->enabled) {
            const auto& c=*level.camera->occlusion;
            const auto failure=camera_occlusion_.bind(*level_.asset,c);
            if (!failure.empty()) std::cerr << "RUNNER_CAMERA_OCCLUSION_DISABLED model="
                << std::quoted(path_utf8(level.model.filename())) << " reason=" << failure << '\n';
            else if (verify_visuals_) std::cout << "RUNNER_CAMERA_OCCLUSION_READY model="
                << std::quoted(path_utf8(level.model.filename())) << " nodes=" << c.nodes.size() << '\n';
        }
        ambient_clip_=-1;
        ambient_duration_=0;
        ambient_started_=presentation_step_;
        ambient_sampled_tick_=~uint64_t(0);
        if (!level.ambient_animation.empty()) {
            level_.animator=level_.asset->getInstance()->getAnimator();
            std::size_t occurrences=0;
            if(level_.animator) for(std::size_t i=0;i<level_.animator->getAnimationCount();++i) {
                const auto* name=level_.animator->getAnimationName(i);
                if(name && level.ambient_animation==name) { ++occurrences;ambient_clip_=static_cast<int>(i); }
            }
            if(occurrences!=1) fail("ambient animation is missing or ambiguous: " + level.ambient_animation);
            ambient_duration_=level_.animator->getAnimationDuration(static_cast<size_t>(ambient_clip_));
            if(!std::isfinite(ambient_duration_) || ambient_duration_<.05f || ambient_duration_>120.f)
                fail("ambient animation must last 0.05..120 seconds");
            if(verify_visuals_) std::cout << "RUNNER_LEVEL_AMBIENT clip=" << std::quoted(level.ambient_animation)
                << " duration_s=" << ambient_duration_ << '\n';
        }
        if (light) {
            scene_lights_.shadow_flags(*level_.asset,true,true);
            if (verify_visuals_) std::cout << "RUNNER_SCENE_PBR renderables=" << level_.asset->getRenderableEntityCount()
                << " points=" << light->point_lights.size() << " key_lux=" << light->key_lux
                << " shadow_map=" << light->shadow_map_size << '\n';
        }
    }
    void create_glb(Model& model,const std::filesystem::path& file,const std::vector<uint8_t>& bytes,
                    gltfio::AssetLoader* owner=nullptr) {
        const auto path=path_utf8(file);
        model.asset_owner=owner?owner:loader_;
        model.asset = model.asset_owner->createAsset(bytes.data(), static_cast<uint32_t>(bytes.size()));
        if (!model.asset || !model.asset->getRenderableEntityCount()) fail("GLB has no renderables: " + path);
        for (size_t i = 0; i < model.asset->getResourceUriCount(); ++i) {
            const auto* uri = model.asset->getResourceUris()[i];
            if (!uri || !std::string_view(uri).starts_with("data:")) fail("GLB external resource: " + path);
        }
    }
    // Only node transform tracks can be reset through the public Filament API.
    // A JSON value "weights" may be a morph track (or an unrelated name);
    // use the cold path in either case, and also for unknown escaped identifiers.
    static bool can_restore_preview_pose(const std::vector<uint8_t>& bytes) {
        if (bytes.size()<20 || bytes[16]!='J' || bytes[17]!='S' || bytes[18]!='O' || bytes[19]!='N') return false;
        const uint32_t length=uint32_t(bytes[12])|(uint32_t(bytes[13])<<8)|(uint32_t(bytes[14])<<16)|(uint32_t(bytes[15])<<24);
        if (!length || length>bytes.size()-20) return false;
        const std::string_view json(reinterpret_cast<const char*>(bytes.data()+20), length);
        if (json.find("\\u")!=json.npos || json.find("KHR_animation_pointer")!=json.npos) return false;
        constexpr std::string_view token="\"weights\"";
        for (size_t at=0;(at=json.find(token,at))!=json.npos;) {
            at+=token.size();
            const auto after=json.find_first_not_of(" \t\r\n",at);
            if (after==json.npos || json[after]!=':') return false;
        }
        return true;
    }
    void load(Model& model,const ModelDefinition& file,const std::array<std::string,WE_POSE_COUNT>* clips,
              uint32_t seat=0,gltfio::AssetLoader* owner=nullptr) {
        const auto path = path_utf8(file.model);
        const auto load_started=profiling_model_?SDL_GetTicksNS():0;
        const auto bytes=read_glb(file.model);
        const auto read_done=profiling_model_?SDL_GetTicksNS():0;
        if (clips && !seat) model.handover_restorable=can_restore_preview_pose(bytes);
        create_glb(model,file.model,bytes,owner);
        if (owner) {
            // Older precompiled ubershaders can expose these optional samplers even
            // without a clear-coat layer. GLTF resource loading replaces real maps.
            auto* instance=model.asset->getInstance();
            if (instance) for (std::size_t i=0;i<instance->getMaterialInstanceCount();++i) {
                auto* material=instance->getMaterialInstances()[i];
                for (const auto* slot:{"clearCoatMap","clearCoatRoughnessMap","clearCoatNormalMap"}) {
                    if (material->getMaterial()->hasParameter(slot))
                        material->setParameter(slot,white_,TextureSampler{});
                }
            }
        }
        const auto asset_done=profiling_model_?SDL_GetTicksNS():0;
        std::unique_ptr<gltfio::TextureProvider> textures(gltfio::createStbProvider(&engine_));
        gltfio::ResourceLoader resources({&engine_, nullptr, true});
        resources.addTextureProvider("image/png", textures.get());
        resources.addTextureProvider("image/jpeg", textures.get());
        if (!resources.loadResources(model.asset)) fail("GLB could not load resources: " + path);
        if (owner==pbr_loader_ && owner)
            model.optical_coverage=pbr_provider_->configure(*model.asset->getInstance());
        const auto resources_done=profiling_model_?SDL_GetTicksNS():0;
        finish_glb(model,file,clips,seat);
        scene_.addEntities(model.asset->getEntities(),model.asset->getEntityCount());
        if (profiling_model_) std::cout << "RUNNER_PREVIEW_TIMING model=" << std::quoted(path_utf8(file.model.filename()))
            << " read_us=" << (read_done-load_started)/1000 << " glb_us=" << (asset_done-read_done)/1000
            << " resources_us=" << (resources_done-asset_done)/1000
            << " bind_us=" << (SDL_GetTicksNS()-resources_done)/1000 << '\n';
    }
    void finish_glb(Model& model,const ModelDefinition& file,const std::array<std::string,WE_POSE_COUNT>* clips,uint32_t seat) {
        const auto path=path_utf8(file.model);
        for (const auto& [slot,options]:file.material_overrides) {
            if (options.seat && *options.seat!=seat) continue;
            auto* instance=model.asset->getInstance();
            MaterialInstance* pulse_material=nullptr;
            const auto result=applyToonSlot(*instance,slot,options.tint_rgb,options.emissive_rgb,
                                            options.emissive_strength_percent*.01f,
                                            options.translucency_percent,options.wetness_percent,options.procedural_cutout_percent,
                                            options.skin_wrap_percent,options.triplanar_rock_percent,
                                            options.surface_class,options.vertex_color_percent,&pulse_material);
            if (result!=ToonSlotResult::applied) {
                std::string reason=result==ToonSlotResult::missing ? "missing" : result==ToonSlotResult::ambiguous
                    ? "ambiguous" : "not compatible with Toon parameters";
                fail("GLB material slot '"+slot+"' "+reason+": "+path);
            }
            if (clips && pulse_material && options.emissive_rgb && options.emissive_pulse_percent.value_or(0)>0)
                model.emissive_pulses.push_back({pulse_material,
                    pulse_material->getParameter<filament::math::float3>("emissiveColor"),
                    *options.emissive_pulse_percent,options.emissive_pulse_ticks});
            if (verify_visuals_) std::cout << "RUNNER_TOON_SLOT seat=" << seat << " slot=" << std::quoted(slot)
                << " tint=" << bool(options.tint_rgb) << " emissive=" << bool(options.emissive_rgb)
                << " emission_percent=" << options.emissive_strength_percent
                << " translucency_percent=" << options.translucency_percent.value_or(-1)
                << " wetness_percent=" << options.wetness_percent.value_or(-1)
                << " procedural_cutout_percent=" << options.procedural_cutout_percent.value_or(-1)
                << " skin_wrap_percent=" << options.skin_wrap_percent.value_or(-1)
                << " triplanar_rock_percent=" << options.triplanar_rock_percent.value_or(-1)
                << " surface_class=" << options.surface_class.value_or(-1)
                << " vertex_color_percent=" << options.vertex_color_percent.value_or(-1)
                << " emissive_pulse_percent=" << options.emissive_pulse_percent.value_or(-1)
                << " emissive_pulse_ticks=" << options.emissive_pulse_ticks << '\n';
        }
        model.asset->releaseSourceData();
        model.scale = float(file.scale_percent) / 100.0f;
        model.model_yaw = file.yaw_degrees * .01745329252f;
        model.offset_y = file.offset_y_cm * .01f;
        const auto bbox = model.asset->getBoundingBox();
        model.bounds = bbox;
        model.height = std::max(.25f, (bbox.max.y - bbox.min.y) * model.scale);
        model.width = std::max(.25f, (bbox.max.x - bbox.min.x) * model.scale);
        model.depth = std::max(.25f, (bbox.max.z - bbox.min.z) * model.scale);
        if (file.ground_to_bounds) model.offset_y -= bbox.min.y * model.scale;
        if (clips) {
            model.animator = model.asset->getInstance()->getAnimator();
            for (size_t i = 0; i < clips->size(); ++i) {
                if ((*clips)[i].empty()) { model.clips[i] = -1; continue; }
                model.clips[i] = index(model, (*clips)[i]);
                if (model.clips[i] < 0) fail("GLB missing animation " + (*clips)[i] + ": " + path);
            }
        }
    }
    void stage_attachment(size_t i,const waterengine::runner::CharacterVisual& character,uint32_t seat=0) {
        if (!character.attachment) return;
        const auto& def = *character.attachment;
        auto& attached = attachments_[i];
        load(attached,def,nullptr,seat);
        bind_attachment(i,def);
    }
    static utils::Entity attachment_socket(const Model& actor,const Attachment& def) {
        utils::Entity socket;
        if (def.socket_local) {
            if (actor.asset->getEntitiesByName(def.socket.c_str(),nullptr,0)!=1 ||
                actor.asset->getEntitiesByName(def.socket.c_str(),&socket,1)!=1)
                fail("attachment socket is missing or ambiguous: " + def.socket);
        } else socket=actor.asset->getFirstEntityByName(def.socket.c_str());
        if (!socket) fail("attachment socket absent: " + def.socket);
        return socket;
    }
    void bind_attachment(size_t i,const Attachment& def) {
        const auto& attached=attachments_[i];
        const auto& actor=actors_[i];
        sockets_[i]=attachment_socket(actor,def);
        socket_name_[i]=def.socket;
        attachment_exact_[i]=def.socket_local;
        attachment_trace_[i]=def.trace_pose;
        if (def.socket_local) {
            using namespace filament::math;
            const auto& t=*def.socket_local;
            const auto& q=t.rotation;
            attachment_transform_[i]=mat4f::translation(float3{t.translation[0],t.translation[1],t.translation[2]}) *
                mat4f{normalize(quatf{q[3],q[0],q[1],q[2]})} *
                mat4f::scaling(float3{t.scale[0],t.scale[1],t.scale[2]});
            return;
        }
        const auto box = attached.asset->getBoundingBox();
        const auto c = box.center();
        const float grip = box.min.y + (box.max.y - box.min.y) * def.grip_percent * .01f;
        using namespace filament::math;
        const auto pivot = def.use_asset_pivot ? float3{} : float3{-c.x,-grip,-c.z};
        attachment_transform_[i] = mat4f::rotation(attached.model_yaw,float3{0,1,0}) *
            mat4f::rotation(def.pitch_degrees*.01745329252f,float3{1,0,0}) *
            mat4f::scaling(float3{actor.scale * attached.scale}) *
            mat4f::translation(pivot + float3{0,attached.offset_y,0});
    }
    void pose_attachment(size_t i) {
        if (!sockets_[i]) return;
        using namespace filament::math;
        auto& tm=engine_.getTransformManager();
        const auto j=tm.getWorldTransform(tm.getInstance(sockets_[i]));
        auto parent=j;
        if (!attachment_exact_[i]) {
            parent=mat4f{float4{normalize(float3{j[0].x,j[0].y,j[0].z}),0},
                         float4{normalize(float3{j[1].x,j[1].y,j[1].z}),0},
                         float4{normalize(float3{j[2].x,j[2].y,j[2].z}),0},j[3]};
        }
        const auto world=parent*attachment_transform_[i];
        tm.setTransform(tm.getInstance(attachments_[i].asset->getRoot()),world);
        if (verify_visuals_ && attachment_trace_[i]) {
            const auto xyz=[](const auto& p){return float3{p.x,p.y,p.z};};
            const auto write=[&](const auto& p){std::cout<<p.x<<','<<p.y<<','<<p.z;};
            std::cout << "RUNNER_SOCKET_TRACE step=" << presentation_step_+1 << " seat=" << i+1
                      << " pose=" << actors_[i].pose << " action_serial=" << actors_[i].action_serial
                      << " type=" << (attachment_exact_[i] ? "socket_local" : "legacy")
                      << " bone=" << std::quoted(socket_name_[i]) << " bone_pos="; write(j[3]);
            std::cout << " weapon_pos="; write(world[3]);
            std::cout << " weapon_x="; write(world[0]);
            std::cout << " weapon_y="; write(world[1]);
            std::cout << " weapon_z="; write(world[2]);
            if (const auto& a=attachment_exact_[i];a && a->grip && a->palm) {
                const auto& g=*a->grip;
                const auto& p=*a->palm;
                const auto grip=world*float4{g[0],g[1],g[2],1};
                const auto palm=j*float4{p[0],p[1],p[2],1};
                std::cout << " grip_m=";write(grip);
                std::cout << " palm_m=";write(palm);
                std::cout << " grip_error_m=" << length(xyz(grip-palm));
            }
            std::cout << '\n';
        }
    }

    static bool preview_attachment(const Character& character) {
        return character.attachment && (!character.preview || character.preview->show_attachment);
    }
    static PreviewVersion preview_version(const Character& a) {
        using namespace std::filesystem;
        PreviewVersion v{a.model,{},file_size(a.model),0,last_write_time(a.model),{}};
        if (preview_attachment(a)) {
            v.weapon=a.attachment->model;
            v.weapon_size=file_size(v.weapon);
            v.weapon_mtime=last_write_time(v.weapon);
        }
        return v;
    }
    void remove_model(Model& m,bool visible) {
        if (m.asset) {
            if (visible) scene_.removeEntities(m.asset->getEntities(),m.asset->getEntityCount());
            m.asset_owner->destroyAsset(m.asset);
            m={};
        }
    }
    void evict_preview() {
        if (warm_preview_) {
            remove_model(warm_preview_->weapon,false);
            remove_model(warm_preview_->body,false);
            warm_preview_.reset();
        }
    }
    void abandon_preview() {
        if (!pending_preview_) return;
        auto& job=*pending_preview_;
        if (job.read.valid()) retired_preview_read_=std::move(job.read);
        if (job.resources && job.resources->asyncGetLoadProgress()<1.f) job.resources->asyncCancelLoad();
        job.resources.reset();
        job.textures.reset();
        remove_model(job.fresh.weapon,false);
        remove_model(job.fresh.body,false);
        pending_preview_.reset();
    }
    void start_upload(PreviewJob& j,Model& m,const ModelDefinition& def,const std::vector<uint8_t>& bytes) {
        const auto from=SDL_GetTicksNS();
        create_glb(m,def.model,bytes);
        const auto created=SDL_GetTicksNS();
        j.textures.reset(gltfio::createStbProvider(&engine_));
        j.resources=std::make_unique<gltfio::ResourceLoader>(gltfio::ResourceConfiguration{&engine_,nullptr,true});
        j.resources->addTextureProvider("image/png",j.textures.get());
        j.resources->addTextureProvider("image/jpeg",j.textures.get());
        if (!j.resources->asyncBeginLoad(m.asset)) fail("could not start preview upload");
        if (profile_preview_) std::cout << "RUNNER_PREVIEW_STREAM model=" << std::quoted(path_utf8(def.model.filename()))
            << " create_us=" << (created-from)/1000 << " schedule_us=" << (SDL_GetTicksNS()-created)/1000 << '\n';
    }
    void record_preview_handover(const Character& def,std::optional<PreviewFileIdentity> identity) {
        auto& body=actors_[0];
        if (!identity || !body.asset || !body.handover_restorable || !def.material_overrides.empty() ||
            preview_file_identity(def.model)!=identity) return;
        auto& transforms=engine_.getTransformManager();
        handover_locals_.reserve(body.asset->getEntityCount());
        for (size_t i=0;i<body.asset->getEntityCount();++i) {
            const auto entity=body.asset->getEntities()[i];
            const auto handle=transforms.getInstance(entity);
            if (handle) handover_locals_.emplace_back(entity,transforms.getTransform(handle));
        }
        handover_version_=identity;
    }
    Model detach_ready_preview() {
        auto& body=actors_[0];
        for (const auto& spec:fabric_) if (spec.seat==1)
            applyFabricSlot(*body.asset->getInstance(),spec.slot,nullptr);
        auto& transforms=engine_.getTransformManager();
        transforms.openLocalTransformTransaction();
        for (const auto& [entity,local]:handover_locals_)
            transforms.setTransform(transforms.getInstance(entity),local);
        transforms.commitLocalTransformTransaction();
        if (body.animator) body.animator->updateBoneMatrices();
        scene_.removeEntities(body.asset->getEntities(),body.asset->getEntityCount());
        auto result=std::exchange(body,Model{});
        result.yaw=0;
        return result;
    }
    void discard_held_preview() {
        if (!held_preview_) return;
        remove_model(held_preview_->body,false);
        held_preview_.reset();
    }
    void set_preview_hidden(bool hide) {
        if (hide==preview_hidden_) return;
        for (const auto* m:{&actors_[0],&attachments_[0]}) if (m->asset) {
            if (hide) scene_.removeEntities(m->asset->getEntities(),m->asset->getEntityCount());
            else scene_.addEntities(m->asset->getEntities(),m->asset->getEntityCount());
        }
        preview_hidden_=hide;
    }
    void swap_preview(PreviewActor ready,const Character& def,bool warm) {
        handover_version_.reset();
        handover_locals_.clear();
        if (ready.weapon.asset) (void)attachment_socket(ready.body,*def.attachment);
        evict_preview();
        auto& body=actors_[0];
        auto& gun=attachments_[0];
        if (body.asset && preview_id_ && displayed_version_) {
            for (const auto& spec:fabric_) if (spec.seat==1)
                applyFabricSlot(*body.asset->getInstance(),spec.slot,nullptr);
            for (auto* m : {&body,&gun}) if (m->asset && !preview_hidden_)
                scene_.removeEntities(m->asset->getEntities(),m->asset->getEntityCount());
            warm_preview_=PreviewActor{preview_id_,*displayed_version_,std::move(body),std::move(gun)};
        } else {
            remove_model(gun,true);
            remove_model(body,true);
        }
        fabric_.clear();
        sockets_[0]={}; socket_name_[0].clear(); attachment_exact_[0].reset(); attachment_trace_[0]=false;
        body=std::move(ready.body);gun=std::move(ready.weapon);displayed_version_=ready.version;
        for (auto* m : {&body,&gun}) if (m->asset)
            scene_.addEntities(m->asset->getEntities(),m->asset->getEntityCount());
        if (gun.asset) bind_attachment(0,*def.attachment);
        preview_id_=ready.id;failed_preview_=0;preview_tick_=0;preview_hidden_=false;
        if (staged_preview_) {
            preview_reveal_ns_=warm?0:SDL_GetTicksNS();
            preview_shot_start_ns_=SDL_GetTicksNS();
            preview_shot_start_=preview_shot_last_;
        } else director_.reset();
        std::cout << "RUNNER_PREVIEW_READY fighter=" << ready.id << " level=" << level_id_ << '\n';
    }
    void update_preview(uint32_t desired) {
        using namespace std::chrono_literals;
        if (retired_preview_read_.valid()) {
            if (retired_preview_read_.wait_for(0ms)!=std::future_status::ready) return;
            try { (void)retired_preview_read_.get(); } catch (const std::exception&) {}
        }
        const uint32_t pending=pending_preview_?pending_preview_->fresh.id:desired;
        try {
            if (!pending_preview_) {
                if (desired==preview_id_ || desired==failed_preview_) return;
                const auto& def=manifest_.characters.at(desired);
                const auto version=preview_version(def);
                if (warm_preview_ && warm_preview_->id==desired && warm_preview_->version==version) {
                    auto ready=std::move(*warm_preview_);
                    warm_preview_.reset();
                    swap_preview(std::move(ready),def,true);
                    if (profile_preview_) std::cout << "RUNNER_PREVIEW_STREAM cache_hit=" << desired
                        << " step=" << presentation_step_ << '\n';
                    return;
                }
                // Only one hidden or pending actor, never three loaded models.
                evict_preview();
                auto j=std::make_unique<PreviewJob>();
                j->fresh.id=desired;j->fresh.version=version;j->start=SDL_GetTicksNS();
                j->source_identity=preview_file_identity(def.model);
                j->read=std::async(std::launch::async,[version] {
                    PreviewRead result{read_glb(version.body),{}};
                    result.body_restorable=can_restore_preview_pose(result.body);
                    if (!version.weapon.empty()) result.weapon=read_glb(version.weapon);
                    return result;
                });
                pending_preview_=std::move(j);
                if (profile_preview_) std::cout << "RUNNER_PREVIEW_STREAM request=" << desired
                    << " step=" << presentation_step_ << '\n';
                return;
            }
            auto& j=*pending_preview_;
            const auto& def=manifest_.characters.at(pending);
            if (j.read.valid()) {
                if (j.read.wait_for(0ms)!=std::future_status::ready) return;
                auto bytes=j.read.get();
                if (pending!=desired) { abandon_preview(); return; }
                if (preview_version(def)!=j.fresh.version) fail("preview source changed on disk");
                j.weapon_bytes=std::move(bytes.weapon);
                j.fresh.body.handover_restorable=bytes.body_restorable;
                start_upload(j,j.fresh.body,def,bytes.body);
                return;
            }
            if (!j.resources) {
                if (pending!=desired) { abandon_preview(); return; }
                j.uploading_weapon=true;
                start_upload(j,j.fresh.weapon,*def.attachment,j.weapon_bytes);
                std::vector<uint8_t>{}.swap(j.weapon_bytes);
                return;
            }
            j.resources->asyncUpdateLoad();
            if (j.resources->asyncGetLoadProgress()<1.f) return;
            j.resources.reset();j.textures.reset();
            if (pending!=desired) { abandon_preview(); return; }
            if (!j.uploading_weapon) {
                finish_glb(j.fresh.body,def,&def.animations,0);
                configure_actor(j.fresh.body,def);
                if (!j.fresh.version.weapon.empty()) return;
            } else finish_glb(j.fresh.weapon,*def.attachment,nullptr,0);
            if (preview_version(def)!=j.fresh.version) fail("preview source changed on disk");
            if (j.fresh.weapon.asset) (void)attachment_socket(j.fresh.body,*def.attachment);
            auto ready=std::move(j.fresh);j.fresh={};
            const auto waited=(SDL_GetTicksNS()-j.start)/1000;
            const auto identity=j.source_identity;
            pending_preview_.reset();
            swap_preview(std::move(ready),def,false);
            record_preview_handover(def,identity);
            if (profile_preview_) std::cout << "RUNNER_PREVIEW_STREAM ready=" << pending
                << " step=" << presentation_step_ << " latency_us=" << waited << '\n';
        } catch (const std::exception& e) {
            abandon_preview();
            failed_preview_=pending;
            std::cerr << "RUNNER_PREVIEW_STREAM_FAILED fighter=" << pending << " error=" << e.what() << '\n';
        }
    }
    void clear_scene_model(Model& b) {
        if (b.asset) {
            scene_.removeEntities(b.asset->getEntities(),b.asset->getEntityCount());
            b.asset_owner->destroyAsset(b.asset);
        }
        b={};
    }
    void release() {
        footstep_draw_.hide();
        footstep_profile_=nullptr;footstep_press_={};
        footstep_grass_count_=0;footstep_reported_=false;
        cinema_sample_.reset();
        cinema_follow_.reset();
        cinema_focus_world_.reset();
        cinema_report_.reset();
        declaration_dim_.clear();
        declaration_cues_={};
        director_.reset();
        staged_preview_=preview_hidden_=false;
        preview_reveal_ns_=preview_shot_start_ns_=0;
        preview_shot_start_.reset();
        preview_shot_last_.reset();
        camera_overlay_ = {};
        camera_overlay_start_ = 0;
        if (screen_fx_.active) {
            screen_fx_ = {};
            rebuild_grade();
            if (environment_) apply_view_effects(environment_);
        }
        fx_lights_pending_={};
        sync_effect_lights();
        script_scene_models_.clear();
        scene_coverage_=false;
        clear_world_pending();
        destroy_scene_model_pools();
        reported_scene_model_=false;
        reported_scene_cues_=reported_scene_loaded_=SIZE_MAX;
        camera_occlusion_.clear();
        abandon_preview();
        evict_preview();
        discard_held_preview();
        displayed_version_.reset();
        handover_version_.reset();
        handover_locals_.clear();
        failed_preview_=0;
        fabric_.clear();
        sockets_ = {};
        socket_name_={};
        attachment_exact_={};
        attachment_trace_={};
        script_effects_ = {};
        vfx_timeline_.reset();
        fx_lights_pending_={};
        fx_depth_.clear();
        vfx_light_rig_.clear();
        melee_clash_.clear();
        effects_.hide_all();
        text_cards_.reset();
        for (auto* m : {&attachments_[0], &attachments_[1], &actors_[0], &actors_[1], &level_}) {
            if (m->asset) {
                scene_.removeEntities(m->asset->getEntities(), m->asset->getEntityCount());
                m->asset_owner->destroyAsset(m->asset);
            }
            *m = {};
        }
    }

    Engine& engine_;
    Scene& scene_;
    View& view_;
    const bool legacy_view_;
    const waterengine::runner::RenderProfile profile_;
    waterengine::runner::SceneWorldRender world_render_{};
    DesktopRenderBudget world_budget_;
    View::ScreenSpaceReflectionsOptions world_ssr_base_{};
    int world_ssr_author_cm_=500;
    int64_t world_gpu_epoch_ns_=0;
    int world_scale_percent_=100, world_width_=0, world_height_=0;
    bool world_fsr_=false, world_dithering_=false;
    bool inspection_active_ = false;
    View::MultiSampleAntiAliasingOptions saved_msaa_{};
    View::BloomOptions saved_bloom_{};
    bool scene_fxaa_ = false;
    View::AntiAliasing scene_aa_before_ = View::AntiAliasing::NONE;
    View::MultiSampleAntiAliasingOptions scene_msaa_before_{};
    const Presentation& manifest_;
    FilamentEnvironment environment_fx_;
    desktop::FilamentWeatherBackdrop weather_backdrop_,celestial_backdrop_;
    filament::Texture* celestial_texture_{};
    bool celestial_backdrop_ready_{};
    desktop::FilamentFootstepDraw footstep_draw_;
    const waterengine::runner::ShowFootsteps* footstep_profile_=nullptr;
    std::array<filament::math::float4,3> footstep_press_{};
    std::array<waterengine::vfx::footsteps::Dust,waterengine::vfx::footsteps::max_dust> footstep_particles_{};
    size_t footstep_grass_count_=0;
    bool footstep_reported_=false;
    std::optional<waterengine::runner::atmosphere::State> day_frame_;
    bool cycle_sky_running_=false,cycle_reported_rain_=false,weather_exposure_applied_=false;
    FilamentGpuDebris gpu_debris_;
    std::string volume_atlas_path_, lens_lut_path_, grade_lut_path_, grade_lut_failed_path_, grade_lut_logged_path_;
    bool grade_lut_active_ = false;
    FilamentSceneLights scene_lights_;
    VfxDepthPass fx_depth_{engine_};
    WaterColorCapture water_source_{engine_};
    FilamentWater water_{engine_, scene_};
    std::array<std::unique_ptr<FilamentWater>,waterengine::runner::scene_water_max_surfaces-1> extra_waters_;
    std::string water_material_path_;
    bool water_capture_pending_{}, reported_water_optics_{}, reported_water_medium_{};
    filament::Texture* water_scene_depth_ = nullptr;
    bool reported_water_{}, reported_water_reflection_{}, reported_water_depth_{};
    bool reported_soft_depth_{};
    VfxLightRig vfx_light_rig_{engine_,scene_};
    waterengine::vfx::LocalLightSlots fx_lights_pending_;
    std::optional<waterengine::vfx::EffectTrack> vfx_timeline_;
    FilamentMeleeClash melee_clash_{engine_,scene_};
    FilamentCameraOcclusion camera_occlusion_{engine_};
    const waterengine::runner::SceneEnvironment* environment_ = nullptr;
    ColorGrading* grade_ = nullptr;
    std::optional<DirectorCue> director_;
    waterengine::script::CameraOverlayCommand camera_overlay_;
    uint64_t camera_overlay_start_ = 0;
    waterengine::script::ScreenFxState screen_fx_;
    std::vector<waterengine::script::MaterialFabric> fabric_;
    std::array<ScriptEffect,32> script_effects_{};
    std::set<std::string> reported_missing_;
    uint64_t presentation_step_ = 0;
    std::optional<uint64_t> combat_tick_;
    bool world_frozen_ = false;
    desktop::StageDeclarationDim declaration_dim_;
    desktop::DeclarationSchedule declaration_cues_;
    waterengine::runner::ProjectileSurfaceLedger projectile_surface_cues_;

    void update_projectile_surfaces(const VisualSelection& s,const we_match_frame_v1& frame,RunnerAudio& audio) {
        using namespace waterengine::runner;
        // In direct mode the provider explicitly consumes and validates confirmed
        // match frames; its event-settlement cursor may trail that snapshot. The
        // network status reader already checks this tick against the actual frame.
        const bool confirmed = s.direct_seat ? s.direct_confirmed_tick==frame.tick :
            s.confirmed && s.confirmed->confirmed_tick==frame.tick;
        if (!s.active || s.paused || world_frozen_ || frame.phase!=WE_MATCH_FIGHTING ||
            !s.projectiles || !confirmed || s.projectiles->tick!=frame.tick) return;
        const auto& level=manifest_.levels.at(s.level);
        if (!level.projectile_surfaces_enabled || level.projectile_surfaces.empty() ||
            !projectile_surface_cues_.begin(s.generation,frame.round,frame.tick)) return;

        // Surface culls are presentation only. Confirmed gameplay effects queued earlier
        // retain priority in the shared transient pool, even for dense shot formations.
        unsigned budget=2;
        for(uint32_t j=0;j<s.projectiles->count;++j) {
            const auto& q=s.projectiles->live[j];
            if(!q.owner || q.owner>s.roster.size()) continue;
            const auto& visual=manifest_.characters.at(s.roster[q.owner-1]).projectile_effects;
            const auto style=visual.find(q.skill_slot);
            if(style==visual.end() || (!style->second.surface_cross&&!style->second.surface_skim_cm)) continue;
            const SurfacePoint curr{q.x,q.y,q.z};
            const auto previous=projectile_surface_cues_.sample({q.owner,q.skill_slot,q.sequence,q.member,q.born_tick},
                q.expires_tick,curr);
            if(!previous) continue;
            const auto dx=previous->contiguous ? float(double(q.x)-previous->before[0]) : float(q.vx);
            const auto dz=previous->contiguous ? float(double(q.z)-previous->before[2]) : float(q.vz);
            for(unsigned i=0;i<level.projectile_surfaces.size();++i) {
                if(previous->consumed&(1u<<i))continue;
                const auto& surface=level.projectile_surfaces[i];
                std::optional<ProjectileSurfaceContact> contact;
                bool skim=false;
                if(previous->contiguous&&style->second.surface_cross&&!surface.cross_effect.empty())
                    contact=sample_projectile_surface(surface.face,previous->before,curr,0);
                if(!contact && frame.tick>q.born_tick && style->second.surface_skim_cm&&!surface.skim_effect.empty()) {
                    contact=previous->contiguous ?
                        sample_projectile_surface(surface.face,previous->before,curr,style->second.surface_skim_cm*60) :
                        sample_projectile_skim_pose(surface.face,curr,{q.vx,q.vy,q.vz},style->second.surface_skim_cm*60);
                    skim=contact.has_value();
                }
                if(!contact || !projectile_surface_cues_.take(previous->track,i) || !budget) continue;
                --budget;
                const auto& v=surface.face;
                const auto& pos=contact->point;
                waterengine::vfx::Vec3 at{pos[0]/6000.f,pos[1]/6000.f,pos[2]/6000.f};
                const float off=.025f*v.normal;
                if(v.axis==0)at.x+=off; else if(v.axis==1)at.y+=off; else at.z+=off;
                float vx=dx,vz=dz;
                if(!skim) {
                    // Slope the streak along the material tangent on a graze,
                    // or away from the authored normal when facing it squarely.
                    if(v.axis==0)vx=-.25f*dx;
                    if(v.axis==2)vz=-.25f*dz;
                }
                const float yaw=std::atan2(vz,vx);
                const float strength=skim ? .82f : .50f+.40f*std::sqrt(contact->incidence);
                const auto& fx=skim ? surface.skim_effect : surface.cross_effect;
                if(!enqueue_effect(manifest_.effects.at(fx),at,yaw,combat_tick_.value_or(presentation_step_),
                    strength,skim ? 1.10f : .33f)) continue;
                if(!skim && !surface.audio.empty() && surface.gain_percent)
                    audio.play(surface.audio,float(surface.gain_percent)*.01f*strength);
                if(verify_visuals_) std::cout<<"RUNNER_PROJECTILE_SURFACE tick="<<frame.tick
                    <<" round="<<frame.round<<" owner="<<q.owner<<" slot="<<q.skill_slot
                    <<" sequence="<<q.sequence<<" member="<<q.member<<" born="<<q.born_tick
                    <<" face="<<i<<" material="<<surface.material<<" mode="<<(skim?"skim":"cross")
                    <<" point_m="<<pos[0]/6000.f<<','<<pos[1]/6000.f<<','<<pos[2]/6000.f
                    <<" incidence_sq="<<contact->incidence<<" effect="<<fx<<" gameplay=0\n";
            }
        }
    }

    void update_declaration_dim(const VisualSelection& selection,const we_match_frame_v1& frame) {
        const auto& config=manifest_.declaration_dim;
        if (!config || !config->enabled) return;
        declaration_cues_.round(selection.generation,frame.round);
        if (!selection.confirmed || !selection.pose || selection.paused || world_frozen_ ||
            frame.phase!=WE_MATCH_FIGHTING || selection.confirmed->confirmed_tick!=frame.tick) {
            declaration_dim_.set(1.f);
            return;
        }
        const auto& pose=*selection.pose;
        const auto& read=*selection.confirmed;
        for (size_t i=0;i<actors_.size();++i) {
            if(pose.pose[i]!=WE_POSE_CAST || !(pose.flags[i]&WE_VISUAL_ACTION_TICK_AUTHORITATIVE)) continue;
            const auto slot=read.action_slot[i];
            const auto& list=manifest_.characters.at(selection.roster[i]).declaration_skills;
            if(std::find(list.begin(),list.end(),slot)==list.end()) continue;
            if(!declaration_cues_.observe(unsigned(i),pose.action_serial[i],pose.action_tick[i],
                                          frame.tick,unsigned(config->duration_ticks))) continue;
            if(!declaration_dim_.bound()) {
                std::array assets{actors_[0].asset,actors_[1].asset,attachments_[0].asset,attachments_[1].asset};
                declaration_dim_.bind(level_.asset,assets);
            }
            if(verify_visuals_) std::cout<<"RUNNER_DECLARATION_DIM tick="<<frame.tick<<" round="<<frame.round
                <<" seat="<<i+1<<" slot="<<slot<<" serial="<<pose.action_serial[i]
                <<" percent="<<config->percent<<" duration_ticks="<<config->duration_ticks
                <<" stage_materials="<<declaration_dim_.count()<<'\n';
        }
        declaration_dim_.set(1.f-.01f*float(config->percent)*declaration_cues_.weight(frame.tick));
    }
    desktop::ConfirmedSlowMotion slow_motion_;
    desktop::SlowMotionSample slow_sample_;
    struct SlowActor { int clip=-1; uint32_t serial{}; float scale{}; };
    std::array<SlowActor,2> slow_actors_{};
    uint32_t logged_camera_tick_ = 0;
    bool reported_vfx_limit_ = false, confirmed_provider_ = false;
    waterengine::runner::ConfirmedCueLedger confirmed_events_;
    double camera_boom_ = 0;
    Material *opaque_ = nullptr, *alpha_ = nullptr, *mask_ = nullptr, *scene_instanced_ = nullptr, *scene_instanced_lod_ = nullptr;
    utils::NameComponentManager names_{utils::EntityManager::get()};
    FilamentVfxRenderer effects_;
    FilamentFlowRibbons flow_ribbons_;
    FilamentTextCards text_cards_;
    size_t reported_text_cards_active_ = SIZE_MAX, reported_text_cards_textures_ = SIZE_MAX;
    uint64_t reported_text_cards_uploads_ = ~uint64_t(0), reported_text_cards_updates_ = ~uint64_t(0);
    VolumeScreenPass screen_vfx_{engine_};
    std::vector<waterengine::vfx::FlowRibbonCue> active_flow_cues_,stage_link_cues_;
    std::array<Texture*,waterengine::runner::projectile_atlas_max_slots> projectile_textures_{};
    std::vector<Texture*> effect_textures_;
    std::map<const Effect*,uint16_t> effect_texture_slots_;
    Texture* white_ = nullptr;
    std::unique_ptr<ToonMaterialProvider> provider_;
    gltfio::AssetLoader* loader_ = nullptr;
    gltfio::AssetLoader* pbr_loader_ = nullptr;
    std::unique_ptr<PbrOptics> pbr_provider_;
    Model level_;
    bool scene_coverage_=false;
    bool reported_box_coats_=false;
    struct ScriptSceneModel {
        struct BaseColor { filament::MaterialInstance* material; filament::math::float4 color; };
        // One gltfio instance of a pooled scene asset: own entities/transforms/animator and
        // per-instance material instances, shared vertex/index buffers, textures and materials.
        struct Instance {
            gltfio::FilamentInstance* instance = nullptr;
            gltfio::Animator* animator = nullptr;
            std::vector<BaseColor> base_colors;
            std::unique_ptr<waterengine::desktop::character_stage::Instance> stage;
            bool stage_checked=false, stage_report=false;
            bool in_scene = false;
            bool optical_coverage=false;
        };
        // Pooled scene asset: source data is retained so createInstance() stays available
        // (releaseSourceData() is deliberately never called on pooled assets).
        struct Pool {
            uint32_t role{}; bool pbr{}; bool pbr_loader=false;
            gltfio::AssetLoader* owner = nullptr;
            gltfio::FilamentAsset* asset = nullptr;
            ModelDefinition def;
            std::array<int, WE_POSE_COUNT> clips{};
            std::vector<uint8_t> bytes;
            float scale=1, model_yaw=0, offset_y=0;
            uint64_t anim_tick=0; // W2: deterministic cue tick for emissive pulses
            filament::Aabb bounds{};
            filament::math::float3 bound_center{}; float bound_radius=0;
            std::vector<std::unique_ptr<Instance>> instances;
            std::vector<Instance*> free_list;
            std::unique_ptr<waterengine::desktop::character_stage::Pool> stage;
            bool stage_checked=false;
            bool morph=false;
            std::vector<gltfio::FilamentAsset*> extra_assets;
            void destroy_assets() {
                for (auto* extra:extra_assets) owner->destroyAsset(extra);
                if (asset) owner->destroyAsset(asset);
            }
            // W1-c: GPU instancing + LOD path for untextured static assets.
            bool batchable = false, world_packed = false;
            desktop::scenebatch::Asset batch_asset;
            std::unique_ptr<desktop::scenebatch::PoolRenderer> batch_renderer;
        };
        uint32_t role{}; bool pbr{}; bool visible=true;
        bool seen=false; // W1-e per-frame cue membership marker (not persisted state)
        bool w14_has_socket=false,w14_report_socket=false,w14_report_link=false;
        Instance* instance = nullptr;
        Pool* pool = nullptr;
        std::array<int, WE_POSE_COUNT> clips{};
        float scale=1, model_yaw=0, offset_y=0;
        filament::math::float3 bound_center{}; float bound_radius=0;
        // W1-c batched-slot state (no gltfio instance is created for these cues).
        bool batch=false, drawn=false, in_frustum=true;
        filament::math::mat4f world{};
        filament::math::float4 tint_linear{1,1,1,1};
        uint32_t tint_rgb=0xFFFFFFFFu; // W1-e cache: sRGB tint -> linear only when it changes
    };
    static int animation_index(gltfio::Animator* animator,std::string_view wanted) {
        if (!animator) return -1;
        for (size_t i = 0; i < animator->getAnimationCount(); ++i) {
            const auto* name = animator->getAnimationName(i);
            if (name && name == wanted) return int(i);
        }
        return -1;
    }
    void apply_pbr_scene_defaults(gltfio::FilamentInstance& instance) {
        // Older precompiled ubershaders can expose these optional samplers even
        // without a clear-coat layer. GLTF resource loading replaces real maps.
        for (std::size_t i=0;i<instance.getMaterialInstanceCount();++i) {
            auto* material=instance.getMaterialInstances()[i];
            if (!material || !material->getMaterial()) continue;
            for (const auto* slot:{"clearCoatMap","clearCoatRoughnessMap","clearCoatNormalMap"}) {
                if (material->getMaterial()->hasParameter(slot))
                    material->setParameter(slot,white_,TextureSampler{});
            }
        }
    }
    void configure_scene_instance(ScriptSceneModel::Pool& pool, gltfio::FilamentInstance& instance, ScriptSceneModel::Instance& rec) {
        if (pool.pbr_loader) rec.optical_coverage=pbr_provider_->configure(instance);
        if (pool.pbr_loader) apply_pbr_scene_defaults(instance);
        const auto path=path_utf8(pool.def.model);
        for (const auto& [slot,options]:pool.def.material_overrides) {
            if (options.seat && *options.seat!=0) continue;
            const auto result=applyToonSlot(instance,slot,options.tint_rgb,options.emissive_rgb,
                                            options.emissive_strength_percent*.01f,
                                            options.translucency_percent,options.wetness_percent,options.procedural_cutout_percent,
                                            options.skin_wrap_percent,options.triplanar_rock_percent,
                                            options.surface_class,options.vertex_color_percent);
            if (result!=ToonSlotResult::applied) {
                std::string reason=result==ToonSlotResult::missing ? "missing" : result==ToonSlotResult::ambiguous
                    ? "ambiguous" : "not compatible with Toon parameters";
                fail("GLB material slot '"+slot+"' "+reason+": "+path);
            }
            if (verify_visuals_) std::cout << "RUNNER_TOON_SLOT seat=0 slot=" << std::quoted(slot)
                << " tint=" << bool(options.tint_rgb) << " emissive=" << bool(options.emissive_rgb)
                << " emission_percent=" << options.emissive_strength_percent
                << " translucency_percent=" << options.translucency_percent.value_or(-1)
                << " wetness_percent=" << options.wetness_percent.value_or(-1)
                << " procedural_cutout_percent=" << options.procedural_cutout_percent.value_or(-1)
                << " skin_wrap_percent=" << options.skin_wrap_percent.value_or(-1)
                << " triplanar_rock_percent=" << options.triplanar_rock_percent.value_or(-1)
                << " surface_class=" << options.surface_class.value_or(-1)
                << " vertex_color_percent=" << options.vertex_color_percent.value_or(-1)
                << " emissive_pulse_percent=" << options.emissive_pulse_percent.value_or(-1)
                << " emissive_pulse_ticks=" << options.emissive_pulse_ticks << '\n';
        }
        rec.base_colors.clear();
        for (std::size_t i=0;i<instance.getMaterialInstanceCount();++i) {
            auto* mat=instance.getMaterialInstances()[i];
            if (!mat || !mat->getMaterial() || !mat->getMaterial()->hasParameter("baseColorFactor")) continue;
            const auto color=mat->getParameter<filament::math::float4>("baseColorFactor");
            rec.base_colors.push_back({mat,color});
        }
    }
    using WorldKey=std::pair<uint32_t,bool>;
    struct WorldJob {
        WorldKey id;
        uint64_t configured_tick{};
        ScriptSceneModel::Pool held;
        gltfio::FilamentInstance* first=nullptr;
        std::array<std::string,WE_POSE_COUNT> clips;
        std::future<desktop::world_stream::BlobSet> work;
        std::array<std::vector<uint8_t>,2> low;
        std::unique_ptr<gltfio::TextureProvider> textures;
        std::unique_ptr<gltfio::ResourceLoader> resources;
    };
    std::unique_ptr<WorldJob> world_job_;
    std::future<desktop::world_stream::BlobSet> retired_world_read_;
    std::set<WorldKey> world_failed_;
    uint64_t world_resident_bytes_=0;
    unsigned world_reported_fallback_=0;
    ScriptSceneModel::Pool make_scene_pool(uint32_t role,bool pbr,const ModelDefinition& file) {
        ScriptSceneModel::Pool pool;
        pool.role=role; pool.pbr=pbr;
        pool.pbr_loader=pbr && pbr_loader_!=nullptr;
        pool.owner=pool.pbr_loader?pbr_loader_:loader_;
        pool.def=file;
        return pool;
    }
    gltfio::FilamentInstance* create_scene_pool_asset(ScriptSceneModel::Pool& pool) {
        const auto path=path_utf8(pool.def.model);
        gltfio::FilamentInstance* first=nullptr;
        pool.asset=pool.owner->createInstancedAsset(pool.bytes.data(),
            static_cast<uint32_t>(pool.bytes.size()),&first,1);
        if (!pool.asset || !first || !pool.asset->getRenderableEntityCount())
            fail("GLB has no renderables: " + path);
        for (size_t i = 0; i < pool.asset->getResourceUriCount(); ++i) {
            const auto* uri = pool.asset->getResourceUris()[i];
            if (!uri || !std::string_view(uri).starts_with("data:")) fail("GLB external resource: " + path);
        }
        if (pool.pbr_loader) apply_pbr_scene_defaults(*first);
        return first;
    }
    void finish_scene_pool(ScriptSceneModel::Pool& pool,gltfio::FilamentInstance* first,
        const std::array<std::string,WE_POSE_COUNT>& animations,
        std::array<std::vector<uint8_t>,2>* low=nullptr) {
        const auto& file=pool.def;
        const auto path=path_utf8(file.model);
        const auto role=pool.role;
        const auto pbr=pool.pbr;
        pool.scale = float(file.scale_percent) / 100.0f;
        pool.model_yaw = file.yaw_degrees * .01745329252f;
        pool.offset_y = file.offset_y_cm * .01f;
        pool.bounds = first->getBoundingBox();
        // Conservative local-space bounding sphere for CPU frustum culling (W1-b).
        pool.bound_center = (pool.bounds.min + pool.bounds.max) * 0.5f;
        const auto half_extent=pool.bounds.max - pool.bounds.min;
        pool.bound_radius = std::sqrt(half_extent.x*half_extent.x+half_extent.y*half_extent.y+
                                      half_extent.z*half_extent.z) * 0.5f;
        if (file.ground_to_bounds) pool.offset_y -= pool.bounds.min.y * pool.scale;
        auto* animator=first->getAnimator();
        for (size_t i = 0; i < animations.size(); ++i) {
            if (animations[i].empty()) { pool.clips[i] = -1; continue; }
            pool.clips[i] = animation_index(animator, animations[i]);
            if (pool.clips[i] < 0) fail("GLB missing animation " + animations[i] + ": " + path);
        }
        auto rec=std::make_unique<ScriptSceneModel::Instance>();
        rec->instance=first; rec->animator=animator;
        configure_scene_instance(pool,*first,*rec);
        // Only instances present at resource upload receive morph position deltas.
        for (size_t i=0;i<first->getEntityCount();++i) {
            auto& rm=engine_.getRenderableManager();
            const auto ri=rm.getInstance(first->getEntities()[i]);
            if (ri && rm.getMorphTargetCount(ri)) {
                pool.morph=true;
                pool.free_list.push_back(rec.get());
                break;
            }
        }
        pool.instances.push_back(std::move(rec));
        // W1-c: untextured static assets take the GPU-instanced LOD path.
        if (!pbr && file.material_overrides.empty() && scene_instanced_) {
            pool.batch_asset=desktop::scenebatch::parse_asset(pool.bytes);
            if (pool.batch_asset.batchable) {
                if(low && !(*low)[0].empty()){
                    auto a=desktop::scenebatch::parse_asset((*low)[0],false);
                    auto b=desktop::scenebatch::parse_asset((*low)[1],false);
                    const bool replaced=desktop::scenebatch::replace_with_baked_lods(pool.batch_asset,a,b);
                    if(verify_visuals_)std::cout<<"RUNNER_WORLD_LOD role="<<role
                        <<" source="<<(replaced?"baked":"runtime_fallback")<<'\n';
                }
                auto renderer=std::make_unique<desktop::scenebatch::PoolRenderer>();
                const auto raw_light=filament::math::float3{.48f,.72f,.55f};
                const float light_len=std::sqrt(raw_light.x*raw_light.x+raw_light.y*raw_light.y+raw_light.z*raw_light.z);
                const auto light_dir=raw_light/(light_len>0?light_len:1.f);
                if (renderer->init(engine_,scene_,scene_instanced_,pool.batch_asset,light_dir,
                                   filament::math::float3{1,1,1},filament::math::float3{.66f,.60f,.74f},
                                   filament::math::float3{.28f,.34f,.52f},scene_instanced_lod_)) {
                    pool.batchable=true;
                    pool.batch_renderer=std::move(renderer);
                    if (verify_visuals_) std::cout << "RUNNER_SCENE_MODEL_BATCH role=" << role
                        << " primitives=" << pool.batch_asset.primitives.size() << " lod=3\n";
                }
            } else if (verify_visuals_) {
                std::cout << "RUNNER_SCENE_MODEL_FALLBACK role=" << role
                    << " reason=" << pool.batch_asset.reason << '\n';
            }
        }
    }
    std::pair<ScriptSceneModel::Pool*,bool> ensure_scene_model_pool(
            uint32_t role,const ModelDefinition& file,
            const std::array<std::string,WE_POSE_COUNT>& animations,bool pbr) {
        const auto key=std::pair{role,bool(pbr)};
        if (auto found=scene_model_pools_.find(key); found!=scene_model_pools_.end())
            return {&found->second,false};
        if(const auto* cfg=packed_world_model(role);cfg && manifest_.world_pack->enabled){
            request_world_pool(role,pbr,file,animations,*cfg);
            return {nullptr,false};
        }
        auto pool=make_scene_pool(role,pbr,file);
        const auto path=path_utf8(file.model);
        pool.bytes=read_glb(file.model);
        try {
            auto* first=create_scene_pool_asset(pool);
            std::unique_ptr<gltfio::TextureProvider> textures(gltfio::createStbProvider(&engine_));
            gltfio::ResourceLoader resources({&engine_, nullptr, true});
            resources.addTextureProvider("image/png", textures.get());
            resources.addTextureProvider("image/jpeg", textures.get());
            if (!resources.loadResources(pool.asset)) fail("GLB could not load resources: " + path);
            finish_scene_pool(pool,first,animations);
        } catch (...) {
            // The unfinished pool is not yet owned by scene_model_pools_; a
            // missing authored clip must release its glTF material instances.
            if(pool.batch_renderer)pool.batch_renderer->shutdown();
            pool.destroy_assets();
            throw;
        }
        auto [it,_]=scene_model_pools_.emplace(key,std::move(pool));
        return {&it->second,true};
    }
    const waterengine::runner::WorldPackedModel* packed_world_model(uint32_t role) const noexcept {
        if(!manifest_.world_pack)return nullptr;
        const auto& entries=manifest_.world_pack->models;
        if(const auto it=entries.find(role);it!=entries.end())return &it->second;
        return nullptr;
    }
    const ModelDefinition* scene_model_definition(uint32_t role) const noexcept {
        if(const auto* item=packed_world_model(role);item && item->prop)return &*item->prop;
        if(const auto it=manifest_.characters.find(role);it!=manifest_.characters.end())return &it->second;
        return nullptr;
    }
    static void free_world_pending(WorldJob& j) {
        if(j.resources) j.resources->asyncCancelLoad();
        j.resources.reset();j.textures.reset();
        if(j.held.batch_renderer) {
            j.held.batch_renderer->shutdown();j.held.batch_renderer.reset();
        }
        j.held.destroy_assets();
        j.held.asset=nullptr;
    }
    void clear_world_pending() {
        if(world_job_) {
            if(world_job_->work.valid()) {
                // Do not join an in-progress OS file read during scene changes.
                // New jobs remain blocked until the single retired read is ready.
                retired_world_read_=std::move(world_job_->work);
            }
            free_world_pending(*world_job_);
            world_job_.reset();
        }
        world_failed_.clear();
        world_resident_bytes_=0;
    }
    void release_retired_world_read() {
        using namespace std::chrono_literals;
        if(retired_world_read_.valid() &&
           retired_world_read_.wait_for(0ms)==std::future_status::ready)
            try{(void)retired_world_read_.get();}catch(const std::exception&){}
    }
    void request_world_pool(uint32_t role,bool pbr,const ModelDefinition& def,
             const std::array<std::string,WE_POSE_COUNT>& animations,
             const waterengine::runner::WorldPackedModel& cfg) {
        namespace wp=waterengine::runner::world_pack;
        const WorldKey key{role,pbr};
        if(world_failed_.contains(key))return;
        release_retired_world_read();
        const auto limits=manifest_.world_pack->limits;
        switch(wp::admit_asset(world_resident_bytes_,cfg.source_bytes,
                   world_job_ || retired_world_read_.valid(),limits)){
            case wp::Admission::defer: return;
            case wp::Admission::reject:
                if(world_failed_.insert(key).second)std::cerr<<"RUNNER_WORLD_SKIP role="<<role<<" reason=source_budget\n";
                return;
            case wp::Admission::start: break;
        }
        auto job=std::make_unique<WorldJob>();
        job->id=key;job->configured_tick=presentation_step_;job->clips=animations;
        job->held=make_scene_pool(role,pbr,def);
        try {
            const auto bound=std::min<uint64_t>(limits.read_mib*wp::mib,
                limits.resident_mib*wp::mib - world_resident_bytes_);
            job->work=std::async(std::launch::async,
               [file=def.model, low=cfg.low, bound]{ return desktop::world_stream::load(file,low,bound); });
            if(verify_visuals_)std::cout<<"RUNNER_WORLD_REQUEST role="<<role
                <<" chunk="<<cfg.chunk<<" known_source_bytes="<<cfg.source_bytes
                <<" resident_source_bytes="<<world_resident_bytes_<<" step="<<presentation_step_<<'\n';
            world_job_=std::move(job);
        }catch(const std::exception& e){
            world_failed_.insert(key);
            std::cerr<<"RUNNER_WORLD_SKIP role="<<role<<" reason="<<std::quoted(e.what())<<'\n';
        }
    }
    unsigned pump_world_pool(const std::vector<waterengine::script::SceneModelCue>& cues,
                             const std::string& region,unsigned& bytes) {
        using namespace std::chrono_literals;
        release_retired_world_read();
        if(!world_job_)return 0;
        auto& j=*world_job_;
        const auto key=j.id;
        const bool want=(region.empty()||j.held.def.region.empty()||region==j.held.def.region) &&
            std::any_of(cues.begin(),cues.end(),[&](const auto& q){return q.model==key.first && bool(q.pbr)==key.second;});
        if(!want){
            if(j.work.valid()&&j.work.wait_for(0ms)!=std::future_status::ready)return 0;
            free_world_pending(j);world_job_.reset();
            if(verify_visuals_)std::cout<<"RUNNER_WORLD_DISCARD role="<<key.first<<" step="<<presentation_step_<<'\n';
            return 0;
        }
        try{
            if(j.work.valid()){
                if(j.work.wait_for(0ms)!=std::future_status::ready)return 0;
                auto result=j.work.get();
                j.held.bytes=std::move(result.base);
                j.low=std::move(result.lows);
                j.first=create_scene_pool_asset(j.held);
                j.textures.reset(gltfio::createStbProvider(&engine_));
                if(!j.textures)throw std::runtime_error("world texture provider unavailable");
                j.resources=std::make_unique<gltfio::ResourceLoader>(gltfio::ResourceConfiguration{&engine_,nullptr,true});
                j.resources->addTextureProvider("image/png",j.textures.get());
                j.resources->addTextureProvider("image/jpeg",j.textures.get());
                if(!j.resources->asyncBeginLoad(j.held.asset))throw std::runtime_error("world async upload rejected");
                if(result.companion_failed&&verify_visuals_)
                    std::cout<<"RUNNER_WORLD_LOD_READ_FALLBACK role="<<key.first<<'\n';
                bytes+=static_cast<unsigned>(j.held.bytes.size());
                return 1;
            }
            if(!j.resources)return 0;
            j.resources->asyncUpdateLoad();
            if(j.resources->asyncGetLoadProgress()<1.f)return 0;
            j.resources.reset();j.textures.reset();
            finish_scene_pool(j.held,j.first,j.clips,&j.low);
            j.held.world_packed=true;
            const bool batch=j.held.batchable;
            const size_t persistent=j.held.bytes.size();
            const uint64_t waited=presentation_step_-j.configured_tick;
            scene_model_pools_.emplace(key,std::move(j.held));
            world_resident_bytes_+=persistent;
            world_job_.reset();
            if(verify_visuals_)std::cout<<"RUNNER_WORLD_READY role="<<key.first
                <<" mode="<<(batch?"batch":"bounded_gltfio")<<" steps="<<waited
                <<" resident_source_bytes="<<world_resident_bytes_<<" step="<<presentation_step_<<'\n';
        }catch(const std::exception& e){
            free_world_pending(j);world_job_.reset();world_failed_.insert(key);
            std::cerr<<"RUNNER_WORLD_SKIP role="<<key.first<<" reason="<<std::quoted(e.what())<<'\n';
        }
        return 0;
    }
    void acquire_scene_model_instance(ScriptSceneModel::Pool& pool, ScriptSceneModel& slot) {
        ScriptSceneModel::Instance* rec=nullptr;
        if (!pool.free_list.empty()) {
            rec=pool.free_list.back(); pool.free_list.pop_back();
        } else {
            gltfio::FilamentInstance* instance=nullptr;
            if (pool.morph) {
                // Late createInstance allocates an empty morph buffer in Filament 1.81.2.
                // Upload once per concurrent morph actor, then recycle via the free list.
                auto* extra=pool.owner->createInstancedAsset(pool.bytes.data(),
                    static_cast<uint32_t>(pool.bytes.size()),&instance,1);
                if (!extra || !instance) fail("Cannot instantiate morph actor");
                pool.extra_assets.push_back(extra);
                if (pool.pbr_loader) apply_pbr_scene_defaults(*instance);
                std::unique_ptr<gltfio::TextureProvider> textures(gltfio::createStbProvider(&engine_));
                gltfio::ResourceLoader resources({&engine_, nullptr, true});
                resources.addTextureProvider("image/png", textures.get());
                resources.addTextureProvider("image/jpeg", textures.get());
                if (!resources.loadResources(extra)) fail("Cannot load morph actor resources");
            } else instance=pool.owner->createInstance(pool.asset);
            if (!instance) fail("gltfio::createInstance failed: " + path_utf8(pool.def.model));
            auto owned=std::make_unique<ScriptSceneModel::Instance>();
            owned->instance=instance; owned->animator=instance->getAnimator();
            configure_scene_instance(pool,*instance,*owned);
            rec=owned.get();
            pool.instances.push_back(std::move(owned));
        }
        rec->in_scene=false;
        slot.instance=rec;
        slot.pool=&pool;
        slot.batch=false;
        slot.clips=pool.clips;
        slot.scale=pool.scale; slot.model_yaw=pool.model_yaw; slot.offset_y=pool.offset_y;
        slot.bound_center=pool.bound_center; slot.bound_radius=pool.bound_radius;
        slot.visible=false;
    }
    void acquire_scene_model_batch(ScriptSceneModel::Pool& pool, ScriptSceneModel& slot) {
        slot.instance=nullptr;
        slot.pool=&pool;
        slot.batch=true; slot.drawn=false; slot.in_frustum=true;
        slot.clips=pool.clips;
        slot.scale=pool.scale; slot.model_yaw=pool.model_yaw; slot.offset_y=pool.offset_y;
        slot.bound_center=pool.bound_center; slot.bound_radius=pool.bound_radius;
        slot.visible=false;
    }
    void release_scene_model(ScriptSceneModel& slot) {
        if (slot.batch) { slot=ScriptSceneModel{}; return; }
        if (slot.instance) {
            auto* rec=slot.instance;
            if(rec->stage && slot.pool && slot.pool->stage && rec->animator)
                waterengine::desktop::character_stage::restore(*slot.pool->stage,*rec->stage,
                    engine_.getTransformManager(),*rec->animator);
            rec->stage_report=false;
            if (rec->in_scene && rec->instance) {
                scene_.removeEntities(rec->instance->getEntities(),rec->instance->getEntityCount());
                rec->in_scene=false;
            }
            if (auto pool=scene_model_pools_.find(std::pair{slot.role,bool(slot.pbr)});
                pool!=scene_model_pools_.end()) pool->second.free_list.push_back(rec);
        }
        slot=ScriptSceneModel{};
    }
    void destroy_scene_model_pools() {
        for (auto& [key,pool]:scene_model_pools_) {
            if (pool.batch_renderer) { pool.batch_renderer->shutdown(); pool.batch_renderer.reset(); }
            for (auto& rec:pool.instances) {
                if (rec->in_scene && rec->instance) {
                    scene_.removeEntities(rec->instance->getEntities(),rec->instance->getEntityCount());
                    rec->in_scene=false;
                }
            }
            pool.destroy_assets();
        }
        scene_model_pools_.clear();
    }
    void set_scene_model_visible(ScriptSceneModel& slot, bool show) {
        if (slot.batch) { slot.drawn=show && slot.in_frustum; return; }
        if (!slot.instance || !slot.instance->instance) return;
        auto* rec=slot.instance;
        if (rec->in_scene!=show) {
            auto* instance=rec->instance;
            if (show) scene_.addEntities(instance->getEntities(),instance->getEntityCount());
            else scene_.removeEntities(instance->getEntities(),instance->getEntityCount());
            rec->in_scene=show;
        }
    }
    static float toon_emissive_pulse_factor(int percent, int period_ticks, int tick) {
        if (percent <= 0 || period_ticks <= 0) return 1.f;
        constexpr float tau = 6.28318530718f;
        int wrapped = tick % period_ticks;
        if (wrapped < 0) wrapped += period_ticks;
        const float phase = tau * float(wrapped) / float(period_ticks);
        // Two incommensurate sines read as a hearth/window flicker instead of a
        // mechanical linear ramp; the presentation tick keeps it replayable.
        float wave = 0.5f + 0.5f * (0.65f * std::sin(phase) +
                                    0.35f * std::sin(phase * 2.37f + 1.1f));
        wave = std::clamp(wave, 0.f, 1.f);
        return 1.f - std::clamp(percent, 0, 100) * 0.01f * wave;
    }
    void apply_wind_material_instances(gltfio::FilamentInstance* instance, bool enabled,
            float dir_x, float dir_z, float amplitude_m, float height_m, float ground_y_m,
            float gust, float time_s, int profile,
            const std::array<filament::math::float4,3>& press) {
        if (!instance) return;
        const auto* materials = instance->getMaterialInstances();
        for (size_t i = 0; i < instance->getMaterialInstanceCount(); ++i) {
            auto* mi = materials[i];
            if (!mi) continue;
            const auto* mat = mi->getMaterial();
            if (!mat || !mat->hasParameter("windShape")) continue;
            mi->setParameter("windDirAmp", filament::math::float4{dir_x, 0.0f, dir_z, amplitude_m});
            mi->setParameter("windShape", filament::math::float4{height_m, ground_y_m,
                                                                 enabled ? 1.0f : 0.0f, gust});
            mi->setParameter("windClock", filament::math::float4{time_s, float(profile), 0.0f, 0.0f});
            mi->setParameter("footPress0",press[0]);
            mi->setParameter("footPress1",press[1]);
            mi->setParameter("footPress2",press[2]);
        }
    }
    void sync_scene_model_batches() {
        using namespace filament::math;
        reported_batch_pools_=0; reported_batch_batches_=0; reported_lod_={0,0,0};
        reported_triangles_=0;
        if (scene_model_pools_.empty()) return;
        // Allocate bounded fades in stable role/id order, never by address.
        auto& pools=scene_model_pools_;
        std::map<std::pair<uint32_t,bool>,std::vector<desktop::scenebatch::Item>> per_pool;
        for (auto& [key,pool]:pools) if (pool.batch_renderer) per_pool[key];
        for (const auto& [id,slot]:script_scene_models_) {
            if (!slot.batch || !slot.visible || !slot.drawn) continue;
            const auto found=scene_model_pools_.find(std::pair{slot.role,bool(slot.pbr)});
            if (found==scene_model_pools_.end() || !found->second.batch_renderer) continue;
            desktop::scenebatch::Item item;
            item.world=slot.world;
            item.tint=slot.tint_linear;
            item.center=(slot.world*float4{slot.bound_center,1.f}).xyz;
            item.id=id;
            per_pool[found->first].push_back(item);
        }
        float3 eye{0,0,0};
        if (cull_camera_) {
            const auto d=cull_camera_->getPosition();
            eye={float(d.x),float(d.y),float(d.z)};
        }
        bool wind_on = false;
        int wind_profile=0;
        float wind_dx = 0.70710678f, wind_dz = 0.70710678f, wind_amp = 0.0f;
        float wind_height = 2.0f, wind_ground = 0.0f, wind_gust = 0.35f, wind_time = 0.0f;
        if (environment_ && environment_->effects) {
            const auto& w = environment_->effects->wind;
            wind_on = w.enabled;
            wind_profile=int(w.profile);
            const float yaw = float(w.direction_yaw_deg) * 3.14159265f / 180.0f;
            wind_dx = std::sin(yaw);
            wind_dz = std::cos(yaw);
            wind_amp = float(w.amplitude_cm) * .01f;
            wind_height = float(w.height_cm) * .01f;
            wind_ground = float(w.ground_y_cm) * .01f;
            wind_gust = float(w.gust_percent) * .01f;
            const uint64_t wtick=preview_mode_ ? preview_tick_ :
                combat_tick_.value_or(presentation_step_-ambient_started_);
            wind_time = float(wtick%216000)/60.0f * (float(w.frequency_percent) * .01f);
        }
        static const std::array<filament::math::float4,3> no_press{};
        // W4: non-batched scene_models (textured/alpha/material-override gltfio
        // pools) receive the same deterministic wind uniforms on their toon
        // material instances; characters are not scene_model_pools and stay still.
        for (auto& [key, pool] : scene_model_pools_) {
            if (pool.batchable) continue;
            for (auto& rec : pool.instances)
                if (rec && rec->instance)
                    apply_wind_material_instances(rec->instance, wind_on, wind_dx, wind_dz,
                        wind_amp, wind_height, wind_ground, wind_gust, wind_time,wind_profile,
                        pool.def.footstep_grass?footstep_press_:no_press);
            // W2: tick-driven emissive pulse for non-batched scene_models material
            // overrides (window lamps / hearths); deterministic via presentation tick.
            for (const auto& [slot, options] : pool.def.material_overrides) {
                if (!options.emissive_rgb || !options.emissive_pulse_percent ||
                    *options.emissive_pulse_percent <= 0) continue;
                const uint64_t pulse_tick=preview_mode_ ? pool.anim_tick :
                    combat_tick_.value_or(presentation_step_-ambient_started_);
                const float factor = toon_emissive_pulse_factor(
                    *options.emissive_pulse_percent, options.emissive_pulse_ticks,
                    pulse_tick);
                const float strength = options.emissive_strength_percent * 0.01f * factor;
                for (auto& rec : pool.instances)
                    if (rec && rec->instance)
                        applyToonSlot(*rec->instance, slot, std::nullopt, options.emissive_rgb,
                                      strength, std::nullopt, std::nullopt);
            }
        }
        const desktop::scenebatch::lod::Capacity initial_lod_budget;
        auto lod_budget=initial_lod_budget;
        size_t active_lod_fades=0, capped_lod_fades=0;
        uint8_t min_lod_step=desktop::scenebatch::lod::fade_steps, max_lod_step=0;
        for (auto& [key,items]:per_pool) {
            auto* pool=&pools.at(key);
            const float lod1=float(pool->def.lod1_distance_cm)*.01f;
            const float lod2=float(pool->def.lod2_distance_cm)*.01f;
            pool->batch_renderer->set_wind(wind_on, wind_dx, wind_dz, wind_amp,
                wind_height, wind_ground, wind_gust, wind_time,wind_profile,
                pool->def.footstep_grass?footstep_press_:no_press);
            pool->batch_renderer->sync(items,eye,lod1,lod2,lod_budget);
            const auto& st=pool->batch_renderer->stats();
            if (st.instances) ++reported_batch_pools_;
            reported_batch_batches_+=st.batches;
            reported_triangles_+=st.visible_triangles;
            for (size_t i=0;i<3;++i) reported_lod_[i]+=st.lod_instances[i];
            active_lod_fades+=st.fading;capped_lod_fades+=st.fade_dropped;
            if(st.fading){
                min_lod_step=std::min(min_lod_step,st.min_far_steps);
                max_lod_step=std::max(max_lod_step,st.max_far_steps);
            }
        }
        if(verify_visuals_){
            const std::array<uint64_t,8> summary{
                active_lod_fades,capped_lod_fades,active_lod_fades?uint64_t(min_lod_step):0,
                max_lod_step,initial_lod_budget.extra_triangles-lod_budget.extra_triangles,
                reported_lod_[0],reported_lod_[1],reported_lod_[2]};
            if(summary!=reported_fade_state_&&(summary[0]||summary[1]||
                                             reported_fade_state_[0]||reported_fade_state_[1]))
                std::cout<<"RUNNER_SCENE_LOD_COVERAGE step="<<presentation_step_
                         <<" active="<<summary[0]<<" capped="<<summary[1]
                         <<" far_steps="<<summary[2]<<','<<summary[3]
                         <<" extra_triangles="<<summary[4]
                         <<" settled="<<summary[5]<<','<<summary[6]<<','<<summary[7]<<'\n';
            reported_fade_state_=summary;
        }
    }
    std::map<std::pair<uint32_t,bool>,ScriptSceneModel::Pool> scene_model_pools_;
    std::string scene_model_region_; // W1-e last active region swept for pool unloading
    size_t reported_batch_pools_=0, reported_batch_batches_=0;
    std::array<size_t,3> reported_lod_{0,0,0};
    std::array<uint64_t,8> reported_fade_state_{};
    uint64_t reported_triangles_=0;
    uint64_t reported_scene_triangles_=~uint64_t(0), reported_resident_triangles_=~uint64_t(0);
    size_t reported_scene_drawn_=~size_t(0), reported_scene_culled_=~size_t(0);
    size_t reported_scene_region_culled_=~size_t(0);
    std::string reported_scene_region_;
    std::map<uint32_t,ScriptSceneModel> script_scene_models_;
    FilamentStyleFront style_front_{engine_};
    FilamentWeatherBackdrop style_backdrop_{engine_,scene_};
    const world_style::Scene* style_front_request_{};
    uint32_t style_front_tick_{};
    bool style_sky_active_{},style_fog_active_{};
    std::unique_ptr<WorldCardRenderer> world_cards_;
    const waterengine::runner::WorldCards* world_cards_request_{};
    uint32_t world_cards_tick_=0;
    std::unique_ptr<CloudSeaRenderer> cloud_sea_;
    const waterengine::runner::CloudSea* cloud_sea_request_{};
    uint32_t cloud_sea_tick_=0;
    filament::Camera* cull_camera_ = nullptr; // set by preview/battle/output camera each frame
    std::optional<waterengine::script::FirstPersonCamera> first_person_;
    bool reported_scene_model_=false;
    size_t reported_scene_cues_=SIZE_MAX, reported_scene_loaded_=SIZE_MAX;
    std::array<Model, 2> actors_{}, attachments_{};
    std::array<utils::Entity, 2> sockets_{};
    std::array<std::string,2> socket_name_{};
    std::array<std::optional<waterengine::runner::SocketAttachmentLocal>,2> attachment_exact_{};
    std::array<bool,2> attachment_trace_{};
    std::array<filament::math::mat4f, 2> attachment_transform_{};
    std::string level_id_;
    std::array<uint32_t, 2> roster_{};
    we_match_frame_v1 last_{};
    uint32_t generation_ = 0, ending_visual_ticks_ = 0, direct_seat_=0;
    bool verify_visuals_ = false, reported_effects_ = false;
    std::unique_ptr<desktop::PlatePipeline> plate_pipeline_;
    const waterengine::runner::PlateShow* plate_requested_{};
    const waterengine::runner::PlateShow* plate_failed_{};
    std::optional<uint32_t> plate_tick_;
    bool plate_prepared_=false;
    bool preview_mode_ = false, camera_seeded_ = false;
    bool physical_dof_applied_ = false;
    bool profile_preview_ = false, profiling_model_ = false;
    bool streamed_preview_=false;
    uint32_t desired_preview_=0,failed_preview_=0;
    std::unique_ptr<PreviewJob> pending_preview_;
    std::future<PreviewRead> retired_preview_read_;
    std::optional<PreviewVersion> displayed_version_;
    std::optional<PreviewFileIdentity> handover_version_;
    std::vector<std::pair<utils::Entity,filament::math::mat4f>> handover_locals_;
    std::optional<PreviewActor> warm_preview_;
    std::optional<HeldPreview> held_preview_;
    uint32_t preview_id_ = 0, preview_epoch_ = 0;
    std::optional<waterengine::runner::cinema::TimelineSample> cinema_sample_;
    std::optional<waterengine::runner::cinema::Vector3> cinema_focus_world_;
    std::optional<uint32_t> cinema_follow_;
    std::optional<std::pair<uint32_t,std::string>> cinema_report_;
    uint64_t preview_tick_ = 0;
    std::array<ExposurePose,16> exposure_poses_{};
    size_t exposure_count_=0;
    uint64_t exposure_report_frame_=~uint64_t(0);
    bool exposure_paused_=false, exposure_debris_shifted_=false;
    bool staged_preview_=false, preview_hidden_=false;
    uint64_t preview_reveal_ns_{}, preview_shot_start_ns_{};
    std::optional<PreviewShot> preview_shot_start_, preview_shot_last_;
    int weather_index_{-1};
    bool weather_flashing_{};
    float weather_embers_{};
    waterengine::runner::SceneWeatherSample weather_sample_{};
    bool weather_sampled_{};
    uint64_t ambient_started_{},ambient_sampled_tick_{~uint64_t(0)};
    int ambient_clip_=-1;
    float ambient_duration_=0.f;
    PreviewEffects preview_fx_;
    float camera_side_ = 1;
    filament::math::double3 camera_eye_{}, camera_focus_{}, presented_eye_{};
    waterengine::runner::SeatFollowController seat_follow_;
    waterengine::runner::SeatRenderTrack seat_render_track_;
};

class ReplayWav {
    std::ofstream stream_;
    uint32_t samples_ = 0;
    void le16(uint16_t v) {
        stream_.put(char(v&255)); stream_.put(char(v>>8));
    }
    void le32(uint32_t v) { le16(uint16_t(v)); le16(uint16_t(v>>16)); }
    void header(uint32_t count) {
        stream_.seekp(0);
        stream_.write("RIFF",4); le32(36+count*2); stream_.write("WAVEfmt ",8); le32(16);
        le16(1); le16(1); le32(48000); le32(96000); le16(2); le16(16);
        stream_.write("data",4); le32(count*2);
    }
public:
    explicit ReplayWav(const std::filesystem::path& p) : stream_(p,std::ios::binary|std::ios::trunc) { header(0); }
    bool good() const { return bool(stream_); }
    void append(const std::array<float,800>& chunk) {
        std::array<char,1600> bytes{};
        for (size_t i=0;i<chunk.size();++i) {
            const auto v = std::isfinite(chunk[i]) ? std::clamp(chunk[i],-1.f,1.f) : 0.f;
            const auto s = uint16_t(int16_t(std::lrint(v*32767.f)));
            bytes[i*2] = char(s&255); bytes[i*2+1] = char(s>>8);
        }
        stream_.write(bytes.data(),std::streamsize(bytes.size()));
        samples_ += uint32_t(chunk.size());
    }
    bool finish(uint32_t requested) {
        const std::array<float,800> silence{};
        while (samples_ < requested && stream_) append(silence);
        header(samples_); stream_.flush();
        return bool(stream_);
    }
    uint32_t samples() const { return samples_; }
};

// Borderless uses the current desktop mode; never enters an exclusive physical
// monitor mode. The application may preview and confirm/revert via serials.
class DesktopDisplay {
    using Dto = waterengine::script::DesktopWindowState;
    using Request = waterengine::script::DesktopWindowRequest;
    uint32_t acknowledged_ = 0;
    std::string error_;
public:
    Dto snapshot(SDL_Window& window) const {
        Dto out;
        out.serial=acknowledged_; out.error=error_;
        int w{},h{},pw{},ph{},top{},left{},bottom{},right{};
        SDL_GetWindowSize(&window,&w,&h);
        SDL_GetWindowSizeInPixels(&window,&pw,&ph);
        SDL_Rect usable{};
        const auto display=SDL_GetDisplayForWindow(&window);
        SDL_GetWindowBordersSize(&window,&top,&left,&bottom,&right);
        out.width=uint32_t(std::max(w,0)); out.height=uint32_t(std::max(h,0));
        out.pixel_width=uint32_t(std::max(pw,0)); out.pixel_height=uint32_t(std::max(ph,0));
        out.fullscreen=(SDL_GetWindowFlags(&window)&SDL_WINDOW_FULLSCREEN)!=0;
        if (display && SDL_GetDisplayUsableBounds(display,&usable)) {
            const auto border_x=out.fullscreen?32:left+right;
            const auto border_y=out.fullscreen?48:top+bottom;
            out.max_width=uint32_t(std::clamp(usable.w-border_x,0,7680));
            out.max_height=uint32_t(std::clamp(usable.h-border_y,0,4320));
        }
        return out;
    }
    bool apply(SDL_Window& window,const std::optional<Request>& change) {
        if (!change || acknowledged_==change->serial) return false;
        const auto before=snapshot(window);
        acknowledged_=change->serial;
        error_.clear();
        if (!change->fullscreen && (change->width>before.max_width || change->height>before.max_height)) {
            error_="window_size_not_available";
        } else {
            bool worked;
            if (change->fullscreen) {
                // An unshown replay window never receives the compositor resize.
                // Size only that hidden test drawable to the monitor before asking
                // for the same borderless flag; never change the physical mode.
                bool prepared=true;
                SDL_Rect bounds{};
                const auto display=SDL_GetDisplayForWindow(&window);
                if ((SDL_GetWindowFlags(&window)&SDL_WINDOW_HIDDEN) && !before.fullscreen) {
                    prepared=display && SDL_GetDisplayBounds(display,&bounds) &&
                        SDL_SetWindowSize(&window,bounds.w,bounds.h) && SDL_SyncWindow(&window);
                }
                worked=prepared && SDL_SetWindowFullscreenMode(&window,nullptr) &&
                    SDL_SetWindowFullscreen(&window,true) && SDL_SyncWindow(&window);
            } else {
                worked=(!before.fullscreen || (SDL_SetWindowFullscreen(&window,false) && SDL_SyncWindow(&window))) &&
                    SDL_SetWindowSize(&window,int(change->width),int(change->height)) && SDL_SyncWindow(&window);
                if (worked && (before.width!=change->width || before.height!=change->height || before.fullscreen)) {
                    const auto display=SDL_GetDisplayForWindow(&window);
                    if (display) SDL_SetWindowPosition(&window,SDL_WINDOWPOS_CENTERED_DISPLAY(display),
                                                              SDL_WINDOWPOS_CENTERED_DISPLAY(display));
                }
            }
            const auto after=snapshot(window);
            if (!worked || after.fullscreen!=change->fullscreen ||
                (!change->fullscreen && (after.width!=change->width || after.height!=change->height))) {
                error_="window_change_failed";
                if (before.fullscreen) {
                    SDL_SetWindowFullscreenMode(&window,nullptr);
                    SDL_SetWindowFullscreen(&window,true);
                } else {
                    SDL_SetWindowFullscreen(&window,false);
                    if (before.width && before.height) SDL_SetWindowSize(&window,int(before.width),int(before.height));
                }
                SDL_SyncWindow(&window);
            }
        }
        const auto result=snapshot(window);
        std::cout << "RUNNER_DESKTOP_WINDOW serial=" << result.serial << " fullscreen=" << result.fullscreen
            << " size=" << result.width << 'x' << result.height
            << " pixels=" << result.pixel_width << 'x' << result.pixel_height
            << " error=" << (error_.empty()?"none":error_) << '\n';
        return true;
    }
};

class UiInputRouter {
    using Direction = waterengine::ui::Direction;
    using UiEvent = waterengine::script::UiInputEvent;
    using PreviewEvent = waterengine::script::PreviewPointerEvent;
    using PreviewKind = PreviewEvent::Kind;
    std::deque<UiEvent> edges_;
    std::vector<PreviewEvent> preview_edges_;
    std::optional<waterengine::script::PreviewPointerRegion> preview_area_;
    std::optional<bool> preview_capture_; // false = mouse, true = primary touch
    bool preview_enabled_=false;
    PreviewEvent preview_last_{};
    void preview_cancel() {
        preview_edges_.clear();
        if (preview_capture_) {
            auto cancel=preview_last_;
            cancel.kind=PreviewKind::cancel;
            cancel.dx=cancel.dy=cancel.wheel=0;
            preview_edges_.push_back(cancel);
            preview_capture_.reset();
        }
    }
    void preview_record(PreviewEvent p) {
        if (!preview_edges_.empty() && p.kind==PreviewKind::move &&
            preview_edges_.back().kind==PreviewKind::move) {
            p.dx+=preview_edges_.back().dx;
            p.dy+=preview_edges_.back().dy;
            preview_edges_.back()=p;
        } else if (preview_edges_.size()<32) {
            preview_edges_.push_back(p);
        } else {
            preview_cancel();
            return;
        }
        preview_last_=p;
    }
    waterengine::ui::Rect pointer_bounds(const waterengine::script::UiFrame& ui) const {
        if (!preview_enabled_ || !ui.preview_pointer) return {};
        const auto& a=*ui.preview_pointer;
        const auto v=waterengine::ui::authored_viewport(w,h,ui.scale_mode);
        return waterengine::ui::bounds(v,{a.x,a.y,a.w,a.h});
    }
    bool scroll_owner(float x,float y,const waterengine::script::UiFrame& ui) const {
        using namespace waterengine::ui;
        const Insets safe{insets.left,insets.top,insets.right,insets.bottom};
        return authored_layout(authored_viewport(w,h,ui.scale_mode,safe),ui,state).scroll_region_at(x,y)!=0;
    }
    bool route_preview(float x,float y,bool touch,PreviewKind kind,float wheel,
                       const waterengine::script::UiFrame& ui) {
        using namespace waterengine::ui;
        if (!(std::isfinite(x) && std::isfinite(y))) return false;
        const auto r=pointer_bounds(ui);
        if (!visible(r)) return false;
        const bool captured=preview_capture_ && *preview_capture_==touch;
        const bool capture_motion=kind==PreviewKind::move || kind==PreviewKind::up || kind==PreviewKind::cancel;
        if (capture_motion && !captured) return false;
        if (!capture_motion) {
            if (kind==PreviewKind::down && preview_capture_) return true;
            if (!contains(intersection(r,{0,0,float(w),float(h)}),x,y) ||
                HudOverlay::hitTestAuthoredUi(w,h,x,y,ui,insets,state) ||
                scroll_owner(x,y,ui)) return false;
        }
        PreviewEvent p{kind,touch};
        p.x=std::clamp((x-r.x)/r.w,-8.f,9.f); p.y=std::clamp((y-r.y)/r.h,-8.f,9.f);
        p.view_x=std::clamp(x/float(w),-8.f,9.f); p.view_y=std::clamp(y/float(h),-8.f,9.f);
        p.aspect=float(w)/float(h);
        p.wheel=wheel;
        if (capture_motion && kind!=PreviewKind::cancel) {
            p.dx=p.x-preview_pos_.x; p.dy=p.y-preview_pos_.y;
        }
        if (kind!=PreviewKind::wheel) preview_pos_={p.x,p.y};
        if (kind==PreviewKind::down) { preview_capture_=touch; cancel_press(); }
        preview_record(p);
        if (kind==PreviewKind::up || kind==PreviewKind::cancel) preview_capture_.reset();
        return true;
    }
    waterengine::ui::Point preview_pos_{};
    std::optional<SDL_FingerID> finger_;
    uint32_t slider_id_{};
    bool slider_touch_{};
    waterengine::ui::Point finger_origin_{}, finger_last_{};
    bool dragging_=false;
public:
    waterengine::ui::InteractionState state;
    unsigned scrolls=0;
    SafeAreaInsets insets{};
    int w{},h{},logical_w{},logical_h{};

    void metrics(SDL_Window& window) {
        SDL_GetWindowSize(&window,&logical_w,&logical_h);
        SDL_GetWindowSizeInPixels(&window,&w,&h);
        SDL_Rect safe{};
        insets = {};
        if (logical_w>0 && logical_h>0 && SDL_GetWindowSafeArea(&window,&safe)) {
            insets = {safe.x*w/logical_w,safe.y*h/logical_h,
                      (logical_w-safe.x-safe.w)*w/logical_w,(logical_h-safe.y-safe.h)*h/logical_h};
        }
    }
    void enable_preview(bool value) {
        if (value!=preview_enabled_) preview_cancel();
        preview_enabled_=value;
    }
    void sync(const waterengine::script::UiFrame& frame) {
        const auto pressed=state.pressed;
        const auto layout_changed=HudOverlay::syncAuthoredUi(state,frame);
        if (layout_changed || frame.preview_pointer!=preview_area_) {
            preview_cancel();
            preview_area_=frame.preview_pointer;
        }
        if (layout_changed) {
            edges_.clear();
            if (pressed) record(pressed,UiEvent::Kind::cancel);
            finger_.reset();
            slider_id_=0;
            dragging_=false;
        }
    }
    void apply(waterengine::script::RunnerInput& controls) {
        controls.preview_pointer.swap(preview_edges_);
        preview_edges_.clear();
        if (edges_.empty()) return;
        const auto e=edges_.front(); edges_.pop_front();
        controls.ui_event=e;
        if (e.kind==UiEvent::Kind::activate) controls.menu_item=e.id;
    }
    void focus_lost() {
        preview_cancel();
        edges_.clear();
        if (state.pressed) record(state.pressed,UiEvent::Kind::cancel);
        // Losing focus clears transient pointer interactions, not the page scroll.
        state.hovered=state.pressed=state.focused=0;
        slider_id_=0;
        finger_.reset();
        dragging_=false;
    }
    bool focus_direction(const waterengine::script::UiFrame& ui,Direction d) {
        if (ui.commands.empty()) return false;
        sync(ui);
        const auto targets=HudOverlay::authoredTargets(w,h,ui,insets,state);
        if ((d==Direction::left || d==Direction::right) &&
            std::any_of(ui.commands.begin(),ui.commands.end(),[&](const auto& c) {
                return c.id==state.focused && c.slider && !c.disabled;
            })) return false; // let the author apply slider increments via keyboard/buttons
        const auto next=waterengine::ui::next_focus(targets,state.focused,d);
        if (!next || next==state.focused) return false; // controls such as audio sliders keep their semantic arrows
        focus(next);
        if (HudOverlay::revealAuthoredTarget(w,h,next,ui,insets,state)) { ++scrolls; cancel_press(); }
        return true;
    }
    bool keyboard_activate(const waterengine::script::UiFrame& ui) {
        if (!state.focused || ui.commands.empty()) return false;
        sync(ui);
        const auto targets=HudOverlay::authoredTargets(w,h,ui,insets,state);
        const auto at=std::find_if(targets.begin(),targets.end(),[&](const auto& t) { return t.id==state.focused; });
        if (at==targets.end() || !waterengine::ui::can_activate(*at)) {
            if (ui.layout_id.empty()) return false; // preserve the legacy page keyboard contract
            if (at!=targets.end() && waterengine::ui::can_focus(*at)) {
                if (HudOverlay::revealAuthoredTarget(w,h,at->id,ui,insets,state)) { ++scrolls; cancel_press(); }
            } else state.focused=0;
            return true; // do not pass a hidden/removed target to legacy Lua confirm
        }
        record(state.focused,UiEvent::Kind::activate);
        return true;
    }
    uint32_t mouse_target(float x,float y,const waterengine::script::UiFrame& ui) const {
        if (ui.commands.empty() || logical_w<=0 || logical_h<=0) return 0;
        return HudOverlay::hitTestAuthoredUi(w,h,x*w/logical_w,y*h/logical_h,ui,insets,state);
    }
    bool pointer(const SDL_Event& event,const waterengine::script::UiFrame& ui,bool own_wheel_at_limit=false) {
        if (ui.commands.empty() || logical_w<=0 || logical_h<=0 || w<=0 || h<=0) return false;
        sync(ui);
        float x{},y{}; bool down=false,up=false,abort=false;
        switch(event.type) {
        case SDL_EVENT_MOUSE_WHEEL: {
            if (event.wheel.which==SDL_TOUCH_MOUSEID || !std::isfinite(event.wheel.x) ||
                !std::isfinite(event.wheel.y)) return true;
            const float d = event.wheel.direction==SDL_MOUSEWHEEL_FLIPPED ? 48.f : -48.f;
            x=event.wheel.mouse_x*w/logical_w; y=event.wheel.mouse_y*h/logical_h;
            if (HudOverlay::scrollAuthoredUi(w,h,x,y,
                    std::clamp(event.wheel.x,-100.f,100.f)*d,std::clamp(event.wheel.y,-100.f,100.f)*d,ui,insets,state)) {
                ++scrolls;
                cancel_press();
                state.hovered=HudOverlay::hitTestAuthoredUi(w,h,x,y,ui,insets,state);
                return true;
            }
            if (own_wheel_at_limit && scroll_owner(x,y,ui)) return true;
            const float n=std::clamp(event.wheel.y*(d>0?-1.f:1.f),-100.f,100.f);
            return n!=0.f && route_preview(x,y,false,PreviewKind::wheel,n,ui);
        }
        case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_UP:
            if (event.button.which == SDL_TOUCH_MOUSEID || event.button.button!=SDL_BUTTON_LEFT) return true;
            x=event.button.x*w/logical_w; y=event.button.y*h/logical_h;
            down=event.type==SDL_EVENT_MOUSE_BUTTON_DOWN; up=!down;
            if (slider_pointer(ui,x,y,down,up,false,false)) return true;
            if (route_preview(x,y,false,down?PreviewKind::down:PreviewKind::up,0,ui)) return true;
            break;
        case SDL_EVENT_MOUSE_MOTION:
            if (event.motion.which == SDL_TOUCH_MOUSEID) return true;
            x=event.motion.x*w/logical_w; y=event.motion.y*h/logical_h;
            if (slider_pointer(ui,x,y,false,false,false,false)) return true;
            if (route_preview(x,y,false,PreviewKind::move,0,ui)) return true;
            break;
        case SDL_EVENT_FINGER_DOWN: case SDL_EVENT_FINGER_UP: case SDL_EVENT_FINGER_MOTION: case SDL_EVENT_FINGER_CANCELED:
            down=event.type==SDL_EVENT_FINGER_DOWN;
            up=event.type==SDL_EVENT_FINGER_UP;
            abort=event.type==SDL_EVENT_FINGER_CANCELED;
            if (down && !finger_) finger_=event.tfinger.fingerID;
            if (!finger_ || *finger_!=event.tfinger.fingerID) return true;
            x=event.tfinger.x*w; y=event.tfinger.y*h;
            if (slider_pointer(ui,x,y,down,up,abort,true)) {
                if (up || abort) finger_.reset();
                return true;
            }
            if (route_preview(x,y,true,down?PreviewKind::down:up?PreviewKind::up:abort?PreviewKind::cancel:PreviewKind::move,0,ui)) {
                if (up || abort) finger_.reset();
                return true;
            }
            if (down) {
                finger_origin_=finger_last_={x,y};
                dragging_=false;
            } else if (!up && !abort) {
                const auto scale=std::max(.01f,waterengine::ui::authored_viewport(w,h,ui.scale_mode).scale);
                if (!dragging_ && std::hypot(x-finger_origin_.x,y-finger_origin_.y)>8.f*scale) {
                    dragging_=true;
                    cancel_press();
                }
                if (dragging_) {
                    if (HudOverlay::scrollAuthoredUi(w,h,finger_origin_.x,finger_origin_.y,
                        (finger_last_.x-x)/scale,(finger_last_.y-y)/scale,ui,insets,state)) ++scrolls;
                    finger_last_={x,y};
                    state.hovered=HudOverlay::hitTestAuthoredUi(w,h,x,y,ui,insets,state);
                    return true;
                }
            }
            if (up || abort) { finger_.reset(); dragging_=false; }
            break;
        default: return false;
        }
        state.hovered=abort ? 0 : HudOverlay::hitTestAuthoredUi(w,h,x,y,ui,insets,state);
        if (down) {
            state.pressed=state.hovered;
            if (state.pressed) {
                focus(state.pressed);
                record(state.pressed,UiEvent::Kind::press);
            }
        }
        if (up || abort) {
            if (state.pressed) record(state.pressed,(!abort && state.pressed==state.hovered)
                                               ? UiEvent::Kind::activate : UiEvent::Kind::cancel);
            state.pressed=0;
        }
        return true;
    }
private:
    bool slider_pointer(const waterengine::script::UiFrame& frame,float x,float y,
                        bool down,bool up,bool abort,bool touch) {
        using namespace waterengine::ui;
        if (slider_id_ && slider_touch_!=touch) return true;
        auto id=slider_id_;
        if (!id && down) id=HudOverlay::hitTestAuthoredUi(w,h,x,y,frame,insets,state);
        if (!id) return false;
        const auto it=std::find_if(frame.commands.rbegin(),frame.commands.rend(),[&](const auto& c){
            return c.id==id && !c.disabled;
        });
        if (it==frame.commands.rend() || !it->slider) {
            if (!slider_id_) return false;
            cancel_press();
            return true;
        }
        if (abort) {
            cancel_press();
            return true;
        }
        if (down && !slider_id_) {
            cancel_press();
            slider_id_=id;
            slider_touch_=touch;
            state.pressed=state.hovered=id;
            focus(id);
        }
        if (!slider_id_) return false;
        const Insets in{insets.left,insets.top,insets.right,insets.bottom};
        const auto box=authored_layout(authored_viewport(w,h,frame.scale_mode,in),frame,state).resolve(authored_placement(*it)).box;
        if (box.w>0.f && std::isfinite(x)) {
            const auto value=std::clamp((x-box.x)/box.w,0.f,1.f);
            if (!edges_.empty() && edges_.back().id==id && edges_.back().kind==UiEvent::Kind::change)
                edges_.back().value=value;
            else if (edges_.size()<32) edges_.push_back({id,UiEvent::Kind::change,value});
        }
        if (up) { slider_id_=0; state.pressed=0; }
        return true;
    }
    void cancel_press() {
        if (state.pressed) record(state.pressed,UiEvent::Kind::cancel);
        state.pressed=0;
        slider_id_=0;
    }
    void record(uint32_t id,UiEvent::Kind kind) {
        if (edges_.size()<32) edges_.push_back({id,kind});
    }
    void focus(uint32_t id) {
        if (state.focused==id) return;
        state.focused=id; record(id,UiEvent::Kind::focus);
    }
};

class GamepadUi {
    std::map<SDL_JoystickID,SDL_Gamepad*> pads_;
public:
    ~GamepadUi() { for (auto [_,pad]:pads_) SDL_CloseGamepad(pad); }
    void lifecycle(const SDL_Event& event) {
        if (event.type==SDL_EVENT_GAMEPAD_ADDED) {
            if (!pads_.contains(event.gdevice.which))
                if (auto* pad=SDL_OpenGamepad(event.gdevice.which)) pads_.emplace(event.gdevice.which,pad);
        } else if (event.type==SDL_EVENT_GAMEPAD_REMOVED) {
            if (auto it=pads_.find(event.gdevice.which);it!=pads_.end()) { SDL_CloseGamepad(it->second); pads_.erase(it); }
        }
    }
};

bool capture_frame(Engine& engine, Renderer& renderer, int w, int h, const std::filesystem::path& path,
                   const waterengine::script::ScreenshotStyle* style = nullptr,
                   int* image_w = nullptr, int* image_h = nullptr) {
    std::vector<uint8_t> pixels(size_t(w) * size_t(h) * 4);
    renderer.readPixels(0, 0, w, h, backend::PixelBufferDescriptor(pixels.data(), pixels.size(),
        backend::PixelDataFormat::RGBA, backend::PixelDataType::UBYTE));
    renderer.endFrame();
    engine.flushAndWait();
    int sw = w, sh = h;
    std::vector<uint8_t> framed;
    const void* surface_pixels = pixels.data();
    if (style && style->framed && compose_postcard(pixels, w, h, *style, framed, sw, sh))
        surface_pixels = framed.data();
    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> surface(
        SDL_CreateSurfaceFrom(sw, sh, SDL_PIXELFORMAT_RGBA32, const_cast<void*>(surface_pixels), sw * 4), SDL_DestroySurface);
    const auto name = path.u8string();
    const std::string utf8(name.begin(), name.end());
    if (image_w) *image_w = sw;
    if (image_h) *image_h = sh;
    return surface && SDL_SavePNG(surface.get(), utf8.c_str());
}

// Axis components live outside the nine ABI action bits. They traverse the
// same physical-key ownership rules and are stripped before simulation.
constexpr uint16_t move_axis_first=1u<<12;
constexpr uint16_t match_action_bits=511;
size_t physical_key(SDL_Scancode code) {
    const auto value=size_t(code);
    return value<512 ? value : 0;
}
size_t physical_mouse(Uint8 button) {
    return button>=1 && button<=5 ? 511+button : 0;
}
size_t physical_id(const std::string& name) {
    if (name=="MouseLeft") return physical_mouse(SDL_BUTTON_LEFT);
    if (name=="MouseMiddle") return physical_mouse(SDL_BUTTON_MIDDLE);
    if (name=="MouseRight") return physical_mouse(SDL_BUTTON_RIGHT);
    if (name=="MouseX1") return physical_mouse(SDL_BUTTON_X1);
    if (name=="MouseX2") return physical_mouse(SDL_BUTTON_X2);
    return physical_key(SDL_GetScancodeFromName(name.c_str()));
}
waterengine::runner::PhysicalBindings compile_controls(const ProjectDesktopControls& controls) {
    waterengine::runner::PhysicalBindings out;
    const auto add=[&](const std::string& name,uint16_t bit) {
        const auto id=physical_id(name);
        if (id==physical_key(SDL_SCANCODE_ESCAPE) || id==physical_key(SDL_SCANCODE_BACKSPACE) ||
            !out.bind(id,bit))
            throw std::invalid_argument("desktop_controls: unknown, reserved or duplicate physical name "+name);
    };
    for (size_t i=0;i<controls.move.size();++i) add(controls.move[i],uint16_t(move_axis_first<<i));
    for (size_t i=0;i<controls.buttons.size();++i)
        for (const auto& name:controls.buttons[i]) add(name,uint16_t(1u<<i));
    return out;
}

struct ReplayFrameTiming {
    struct Sample {
        unsigned step, frame, match_tick;
        int width, height;
        bool active;
        uint64_t work_ns, sync_ns, interval_ns;
    };
    std::vector<Sample> samples;
    std::vector<uint64_t> gpu_duration_ns;
    uint32_t last_gpu_frame=120;
    unsigned begin_frame_retries=0;
    void observe_gpu(const Renderer& renderer) {
        // Frames can become available several submissions later. Read history
        // without another fence, and never turn INVALID/PENDING into zero time.
        auto past=renderer.getFrameInfoHistory(16);
        std::sort(past.begin(),past.end(),[](const auto& a,const auto& b) {return a.frameId<b.frameId;});
        for (const auto& f : past) {
            if (f.frameId<=last_gpu_frame || f.gpuFrameDuration<=0) continue;
            last_gpu_frame=f.frameId;
            gpu_duration_ns.push_back(static_cast<uint64_t>(f.gpuFrameDuration));
        }
    }
    void print_gpu() {
        if (gpu_duration_ns.empty()) {
            std::cout << "RUNNER_GPU_FRAME_TIMING samples=0 source=unavailable\n";
            return;
        }
        std::sort(gpu_duration_ns.begin(),gpu_duration_ns.end());
        const auto p95=(gpu_duration_ns.size()*95+99)/100-1;
        const auto p99=(gpu_duration_ns.size()*99+99)/100-1;
        std::cout << "RUNNER_GPU_FRAME_TIMING samples=" << gpu_duration_ns.size()
                  << " source=filament_gpu_duration p95_us=" << gpu_duration_ns[p95]/1000
                  << " p99_us=" << gpu_duration_ns[p99]/1000 << '\n';
    }
    bool complete(const std::filesystem::path& path) const {
        std::ofstream csv(path,std::ios::out|std::ios::binary);
        if (!csv) return false;
        csv << "step,frame,match_tick,active,width,height,warmup,frame_work_us,sync_us,interval_us\n";
        for (const auto& s : samples)
            csv << s.step << ',' << s.frame << ',' << s.match_tick << ',' << s.active << ','
                << s.width << ',' << s.height << ',' << (s.frame<=120) << ',' << s.work_ns/1000 << ','
                << s.sync_ns/1000 << ',' << s.interval_ns/1000 << '\n';
        csv.flush();
        if (!csv) return false;
        size_t peak_ws=0;
#ifdef _WIN32
        PROCESS_MEMORY_COUNTERS counters{};
        counters.cb=sizeof(counters);
        if (K32GetProcessMemoryInfo(GetCurrentProcess(),&counters,sizeof(counters)))
            peak_ws=counters.PeakWorkingSetSize;
#endif
        std::cout << "RUNNER_FRAME_TIMING_OK frames=" << samples.size()
                  << " begin_frame_retries=" << begin_frame_retries
                  << " readback=0 per_frame_sync=1 peak_working_set_bytes=" << peak_ws << '\n';
        return true;
    }
};

HudOverlayState copy_hud(const waterengine::script::HudViewState& s,
                         const waterengine::script::RunnerMenuView& menu,
                         const waterengine::script::UiFrame& ui) {
    HudOverlayState state;
    state.title = s.title;
    state.hp_text = s.hp_text;
    state.hp_ratio = s.hp_ratio;
    state.mana_text = s.mana_text;
    state.mana_ratio = s.mana_ratio;
    state.lock_badge = s.lock_badge;
    state.alert_text = s.alert_text;
    state.disabled_text = s.disabled_text;
    state.alert_active = s.alert_active;
    state.disabled_badge_visible = s.disabled_badge_visible;
    state.valid = s.valid;
    state.authored_ui = ui;
    if (!menu.rows.empty()) {
        state.menu.visible = true;
        state.menu.hide_hud_behind = !menu.show_hud;
        state.menu.heading = menu.title;
        state.menu.subtitle = menu.subtitle;
        state.menu.footer_hint = menu.footer;
        for (size_t i = 0; i < menu.rows.size(); ++i)
            state.menu.items.push_back({std::to_string(i + 1), menu.rows[i], {}, true, i + 1 == menu.selected});
    }
    return state;
}
} // namespace

#ifdef _WIN32
struct RunnerWindowIcons {
    HICON large_icon{};
    HICON small_icon{};
    bool owned{};

    ~RunnerWindowIcons() {
        if (!owned) return;
        if (large_icon) DestroyIcon(large_icon);
        if (small_icon && small_icon != large_icon) DestroyIcon(small_icon);
    }

    bool install(HWND window, const std::filesystem::path& file) {
        owned = !file.empty();
        const HINSTANCE module = owned ? nullptr : GetModuleHandleW(nullptr);
        const auto name = owned ? file.c_str() : MAKEINTRESOURCEW(IDI_WATERENGINE);
        const UINT flags = owned ? LR_LOADFROMFILE : LR_SHARED;
        const auto icon = [&](int sx, int sy) {
            return static_cast<HICON>(LoadImageW(module, name, IMAGE_ICON,
                                                 GetSystemMetrics(sx), GetSystemMetrics(sy), flags));
        };
        large_icon = icon(SM_CXICON, SM_CYICON);
        small_icon = icon(SM_CXSMICON, SM_CYSMICON);
        if (!large_icon || !small_icon) return false;
        SendMessageW(window, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(large_icon));
        SendMessageW(window, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(small_icon));
        return reinterpret_cast<HICON>(SendMessageW(window, WM_GETICON, ICON_BIG, 0)) == large_icon &&
            reinterpret_cast<HICON>(SendMessageW(window, WM_GETICON, ICON_SMALL, 0)) == small_icon;
    }
};
#endif

RunnerWindowResult run_project_window(const std::string& title, int width, int height,
                                      waterengine::script::LuaHost& lua,
                                      const std::function<void(we_match_input_v1&, const waterengine::script::RunnerInput&)>& tick,
                                      const we_match_frame_v1* native_frame,
                                      const waterengine::runner::Presentation* presentation,
                                      const waterengine::runner::VisualSelection& visuals, bool smoke, bool flow,
                                      const bool* replay_done, const RunnerReplayCapture* capture, RunnerScreenPlayers* screen,
                                      const std::filesystem::path* frame_timing_path,const ProjectDesktopControls* desktop_controls,
                                      const std::filesystem::path& window_icon,
                                      bool frame_rate_overlay,bool paced_fps_replay,
                                      const waterengine::runner::touch_preview::Layout* phone_layout,
                                      const waterengine::script::RunnerState* phone_flow,
                                      waterengine::runner::RenderProfile render_profile,const AuthorUiDesktop* author_ui) {
    const bool hidden = (smoke || replay_done) && !paced_fps_replay;
    const bool single_replay_step = capture || frame_timing_path || paced_fps_replay;
    std::optional<ReplayFrameTiming> timing;
    if (frame_timing_path) timing.emplace();
    Video video;
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) return {0, SDL_GetError()};
    std::optional<waterengine::runner::PhysicalButtons> authored_controls;
    waterengine::runner::desktop::DesktopDoubleTap double_tap;
    uint64_t double_tap_tick=0;
    if (desktop_controls) {
        try {
            authored_controls.emplace(compile_controls(*desktop_controls));
            double_tap.within_ticks=desktop_controls->double_tap_window;
            size_t gesture_index=0;
            for (const auto& binding:desktop_controls->double_tap) {
                const auto code=physical_key(SDL_GetScancodeFromName(binding.key.c_str()));
                if (!code || code==physical_key(SDL_SCANCODE_ESCAPE) ||
                    code==physical_key(SDL_SCANCODE_BACKSPACE) ||
                    gesture_index>=double_tap.bindings.size() ||
                    std::any_of(double_tap.bindings.begin(),double_tap.bindings.end(),
                                [&](const auto& item) {return item.key==code;}))
                    throw std::invalid_argument("desktop_controls: reserved, unknown or duplicate double-tap key");
                double_tap.bindings[gesture_index++]={uint16_t(code),binding.pulse,binding.edge};
            }
            if (capture) for (const auto& entry : capture->physical)
                if (!entry.key.empty() && !physical_id(entry.key))
                    throw std::invalid_argument("physical replay: unknown key "+entry.key);
        }
        catch (const std::invalid_argument& e) { return {0,e.what()}; }
    }
    const auto flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY |
                       (hidden ? SDL_WINDOW_HIDDEN : 0);
    // Leave icon handles valid until after SDL destroys the native window.
#ifdef _WIN32
    RunnerWindowIcons window_icons;
#endif
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow((phone_layout ? title+" | Touch Preview" : title).c_str(), width, height, flags), SDL_DestroyWindow);
    if (!window) return {0, SDL_GetError()};
    auto* native = SDL_GetPointerProperty(SDL_GetWindowProperties(window.get()),
                                          SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
#ifdef _WIN32
    if (native && !window_icons.install(static_cast<HWND>(native), window_icon))
        return {0, window_icon.empty() ? "cannot load embedded WaterEngine icon" :
            "cannot load the project's window.icon as a Windows ICO"};
    if (native)
        std::cout << "WATERENGINE_WINDOW_ICON " << (window_icon.empty() ? "engine-default" : "project-override") << '\n';
#endif
    RenderHost render;
    // Loading two detailed skinned actors can enqueue several MiB before the first flush.
    Engine::Config config{};
    config.minCommandBufferSizeMB = 8;
    config.commandBufferSizeMB = 3 * config.minCommandBufferSizeMB;
    if (!native || !(render.engine = Engine::create(Engine::Backend::OPENGL, nullptr, nullptr, &config))) {
        return {0, "cannot initialize Filament on the SDL window"};
    }
    auto& engine = *render.engine;
    render.swap = engine.createSwapChain(native, (capture || (author_ui && !author_ui->output.empty())) ? SwapChain::CONFIG_READABLE : 0);
    render.renderer = engine.createRenderer();
    render.scene = engine.createScene();
    render.view = engine.createView();
    render.camera = utils::EntityManager::get().create();
    render.camera_view = engine.createCamera(render.camera);
    render.view->setCamera(render.camera_view);
    render.view->setScene(render.scene);
    render.view->setVisibleLayers(main_only_vfx_layer,main_only_vfx_layer);
    render.camera_view->lookAt({0, 3, 8}, {0, 1, 0}, {0,1,0});
    render.camera_view->setProjection(55, double(width)/double(height), .05, 400.0);
    render.view->setPostProcessingEnabled(false);
    if (render_profile != waterengine::runner::RenderProfile::legacy) {
        const auto p=waterengine::runner::desktop_render_profile(render_profile);
        render.view->setAntiAliasing(p.fxaa ? View::AntiAliasing::FXAA : View::AntiAliasing::NONE);
        View::MultiSampleAntiAliasingOptions msaa{};
        msaa.enabled=p.samples>1; msaa.sampleCount=static_cast<uint8_t>(p.samples);
        render.view->setMultiSampleAntiAliasingOptions(msaa);
        View::BloomOptions bloom{};
        bloom.enabled=p.bloom>0.f; bloom.strength=p.bloom; bloom.threshold=true;
        render.view->setBloomOptions(bloom);
        std::cout << "RUNNER_RENDER_PROFILE selected=" << waterengine::runner::render_profile_name(render_profile)
                  << " requested_msaa=" << p.samples << " fxaa=" << p.fxaa
                  << " bloom=" << p.bloom << " shadow_cap=" << p.shadow_map << '\n';
    }
    const char* base = SDL_GetBasePath();
    if (!base || !render.hud.init(engine, std::string(base) + "hud_overlay.filamat")) {
        return {0, "cannot initialize the HUD renderer"};
    }

    std::unique_ptr<ProjectVisuals> project;
    if (presentation && (native_frame || (flow && !presentation->levels.empty()))) {
        project = std::make_unique<ProjectVisuals>(engine, *render.scene, *render.view, *presentation,
            render_profile == waterengine::runner::RenderProfile::legacy, render_profile);
        // Verification logs (RUNNER_RENDER_BUDGET / RUNNER_SCENE_MODELS / ...) must stay available
        // when --frame-timing is requested: VC evidence pairs per-frame CSV with budget counters.
        project->initialize(base, hidden);
        project->profile_preview(bool(timing));
    } else if (native_frame && !init_arena(render, base)) {
        return {0, "cannot initialize procedural arena"};
    }

    if (presentation && !presentation->ui_images.empty()) render.hud.setImageAssets(presentation->ui_images);
    if (presentation && !presentation->ui_fonts.empty())render.hud.setNarrationFonts(presentation->ui_fonts);
    std::optional<ReplayWav> wave;
    if (capture && capture->audio) {
        wave.emplace(capture->directory / "audio.wav");
        if (!wave->good()) return {0,"could not create replay audio"};
    }
    RunnerAudio audio(author_ui?nullptr:presentation,hidden || author_ui);
    waterengine::input::ButtonLatch buttons;
    waterengine::script::RunnerInput controls{};
    UiInputRouter ui_input;
    DesktopDisplay desktop_display;
    namespace touch=waterengine::runner::touch_preview;
    std::optional<touch::Controller> phone;
    if (phone_layout && (!author_ui || author_ui->start_touch)) phone.emplace(*phone_layout);
    bool phone_battle=false,phone_ctrl=false,phone_pin=false;
    unsigned phone_directions=0;
    constexpr int64_t mouse_primary=-63,mouse_secondary=-62;
    std::array<bool,2> phone_mouse{};
    GamepadUi gamepads;
    using Direction = waterengine::ui::Direction;
    const auto navigation = [&](Direction d,bool& legacy) {
        if (!ui_input.focus_direction(lua.ui_frame(),d)) legacy=true;
    };
    const auto confirm = [&] { if (!ui_input.keyboard_activate(lua.ui_frame())) controls.confirm=true; };
    Renderer::ClearOptions clear;
    clear.clear = true;
    clear.clearColor = {0.035f, 0.055f, 0.085f, 1.0f};
    constexpr Uint64 tick_ns = 1'000'000'000 / 60;
    const Uint64 launched = SDL_GetTicksNS();
    Uint64 previous = launched;
    Uint64 elapsed = tick_ns; // Run the first script tick before the first frame.
    unsigned frames = 0, captured = 0;
    size_t pointer_cursor=0, physical_cursor=0;
    const bool physical_fixture=capture && !capture->physical.empty();
    // Separate display-present, GPU completion and submitted clocks.
    // Each gets its own interval history; no fixed simulation tick or readback
    // contributes to the indicator. Poll the driver at most every 100 ms.
    FrameIntervals display_fps, gpu_fps, submitted_fps;
    std::optional<uint32_t> reported_direct_sample, reported_startup_sample;
    bool show_fps=(lua.frame_rate_visible().value_or(frame_rate_overlay) || paced_fps_replay) && !author_ui;
    auto applied_fps=lua.frame_rate_visible();
    bool fps_badge_ready=false;
    unsigned display_rate=0;
    std::optional<bool> sampled_ping;
    const bool sample_fps=!capture && !timing && !smoke && (!replay_done || paced_fps_replay);
    std::uint64_t fps_poll{},fps_refresh{};
    const auto reset_fps=[&] {
        display_fps.reset();gpu_fps.reset();submitted_fps.reset();
        fps_poll=fps_refresh=0;
        display_rate=0;
    };
    bool awaiting_capture_submission = false;
    uint64_t capture_progress = SDL_GetTicksNS();
    unsigned replay_steps = 0;
    uint64_t frame_work_ns=0,last_submit_ns=0;
    // Report the backend's effective scale when a level switches policy,
    // not merely the JSON request. The HUD still renders to the full viewport.
    std::optional<std::array<int,6>> shown_world_scale;
    bool battle_input_owner=false;
    bool left_mouse_owned_by_ui=false;
    waterengine::runner::SeatFollowInput look;
    const auto clear_look=[&] {
        look={};
        if (SDL_GetWindowRelativeMouseMode(window.get())) SDL_SetWindowRelativeMouseMode(window.get(),false);
    };
    const auto route_ui_keyboard=[&](const SDL_Event& event) {
        if (!flow || event.type!=SDL_EVENT_KEY_DOWN || event.key.repeat) return;
        if (battle_input_owner) {
            if (event.key.scancode==SDL_SCANCODE_ESCAPE || event.key.scancode==SDL_SCANCODE_BACKSPACE)
                controls.back=true;
            return;
        }
        switch (event.key.scancode) {
        case SDL_SCANCODE_UP: case SDL_SCANCODE_W: navigation(Direction::up,controls.up); break;
        case SDL_SCANCODE_DOWN: case SDL_SCANCODE_S: navigation(Direction::down,controls.down); break;
        case SDL_SCANCODE_LEFT: case SDL_SCANCODE_A: navigation(Direction::left,controls.left); break;
        case SDL_SCANCODE_RIGHT: case SDL_SCANCODE_D: navigation(Direction::right,controls.right); break;
        case SDL_SCANCODE_TAB: ui_input.focus_direction(lua.ui_frame(),(event.key.mod&SDL_KMOD_SHIFT)
                                                ? Direction::previous : Direction::next); break;
        case SDL_SCANCODE_RETURN: case SDL_SCANCODE_SPACE: confirm(); break;
        case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_BACKSPACE: controls.back=true; break;
        default: break;
        }
    };
    const auto route_authored_event=[&](const SDL_Event& event,bool fixture) {
        if (!authored_controls) return false;
        const bool keyboard=event.type==SDL_EVENT_KEY_DOWN || event.type==SDL_EVENT_KEY_UP;
        const bool mouse=event.type==SDL_EVENT_MOUSE_BUTTON_DOWN || event.type==SDL_EVENT_MOUSE_BUTTON_UP;
        const bool down=event.type==SDL_EVENT_KEY_DOWN || event.type==SDL_EVENT_MOUSE_BUTTON_DOWN;
        if (mouse && event.button.which!=SDL_TOUCH_MOUSEID && event.button.button==SDL_BUTTON_LEFT &&
            (battle_input_owner || left_mouse_owned_by_ui)) {
            if (down) left_mouse_owned_by_ui=ui_input.mouse_target(event.button.x,event.button.y,lua.ui_frame())!=0;
            if (left_mouse_owned_by_ui) {
                if (down) authored_controls->suppress(physical_mouse(SDL_BUTTON_LEFT));
                else {
                    authored_controls->update(physical_mouse(SDL_BUTTON_LEFT),false);
                    left_mouse_owned_by_ui=false;
                }
                ui_input.pointer(event,lua.ui_frame()); // UI capture owns through release.
                return true;
            }
        }
        if (battle_input_owner && event.type==SDL_EVENT_MOUSE_MOTION && !look.manual)
            ui_input.pointer(event,lua.ui_frame()); // allow HUD hover outside relative look
        if (battle_input_owner && project && project->local_seat_camera(visuals.level)) {
            if (mouse && event.button.button==SDL_BUTTON_RIGHT && event.button.which!=SDL_TOUCH_MOUSEID) {
                look.manual=down;
                if (!fixture) SDL_SetWindowRelativeMouseMode(window.get(),look.manual);
                return true;
            }
            if (event.type==SDL_EVENT_MOUSE_MOTION && look.manual) {
                if (event.motion.which!=SDL_TOUCH_MOUSEID &&
                    std::isfinite(event.motion.xrel) && std::isfinite(event.motion.yrel)) {
                    look.dx+=event.motion.xrel; look.dy+=event.motion.yrel;
                }
                return true;
            }
            if (event.type==SDL_EVENT_MOUSE_WHEEL) {
                if (event.wheel.which==SDL_TOUCH_MOUSEID || !std::isfinite(event.wheel.y) ||
                    !std::isfinite(event.wheel.x) || !std::isfinite(event.wheel.mouse_x) ||
                    !std::isfinite(event.wheel.mouse_y)) return true;
                // A captured RMB drag owns its wheel. Otherwise an authored
                // scroll region takes precedence, even at the end of its range.
                if (!look.manual && ui_input.pointer(event,lua.ui_frame(),true)) return true;
                const auto tick_wheel=std::clamp(event.wheel.y,-100.f,100.f);
                look.notches+=event.wheel.direction==SDL_MOUSEWHEEL_FLIPPED ? -tick_wheel : tick_wheel;
                return true;
            }
        }
        const auto key=keyboard ? physical_key(event.key.scancode) : mouse ? physical_mouse(event.button.button) : 0;
        if (key && (!mouse || event.button.which!=SDL_TOUCH_MOUSEID)) {
            if (keyboard) double_tap.route(uint16_t(key),down,event.key.repeat,battle_input_owner,double_tap_tick);
            // UI releases must acknowledge previously suppressed gameplay keys.
            if (!down) authored_controls->update(key,false);
            else if (!battle_input_owner) authored_controls->suppress(key);
            else authored_controls->update(key,true,keyboard && event.key.repeat);
        }
        return mouse && battle_input_owner;
    };
    const auto route_phone=[&](const SDL_Event& event,bool fixture) {
        if(!phone || ui_input.logical_w<=0 || ui_input.logical_h<=0 || ui_input.w<=0 || ui_input.h<=0) return false;
        auto type=event.type;
        if(type==SDL_EVENT_KEY_DOWN || type==SDL_EVENT_KEY_UP) {
            if(event.key.scancode==SDL_SCANCODE_LCTRL || event.key.scancode==SDL_SCANCODE_RCTRL) {
                phone_ctrl=type==SDL_EVENT_KEY_DOWN;
                if(!phone_ctrl && phone_pin) {phone->up(mouse_primary);phone_pin=false;}
            }
            return false;
        }
        if(type==SDL_EVENT_MOUSE_WHEEL) {
            if(!phone_battle) return false;
            if(event.wheel.which==SDL_TOUCH_MOUSEID) return true;
            if(ui_input.pointer(event,lua.ui_frame(),true)) return true;
            const float wheel=event.wheel.direction==SDL_MOUSEWHEEL_FLIPPED ? -event.wheel.y : event.wheel.y;
            const float n=phone->wheel(wheel);
            if(fixture)std::cout<<"RUNNER_TOUCH_PINCH step="<<replay_steps<<" source=wheel delta="<<n<<'\n';
            return true;
        }
        if(type==SDL_EVENT_FINGER_DOWN || type==SDL_EVENT_FINGER_MOTION ||
           type==SDL_EVENT_FINGER_UP || type==SDL_EVENT_FINGER_CANCELED) {
            if(event.tfinger.touchID==SDL_MOUSE_TOUCHID)return true;
            if(!phone_battle){ui_input.pointer(event,lua.ui_frame());return true;}
            const auto id=event.tfinger.fingerID;
            const touch::Point p{event.tfinger.x*ui_input.w,event.tfinger.y*ui_input.h};
            if(type==SDL_EVENT_FINGER_DOWN) {
                const bool hud_hit=ui_input.mouse_target(event.tfinger.x*ui_input.logical_w,
                    event.tfinger.y*ui_input.logical_h,lua.ui_frame())!=0;
                if(!hud_hit && phone->down(id,p,true)) return true;
            } else if(type==SDL_EVENT_FINGER_MOTION && phone->move(id,p)) return true;
            else if((type==SDL_EVENT_FINGER_UP || type==SDL_EVENT_FINGER_CANCELED) && phone->up(id))return true;
            ui_input.pointer(event,lua.ui_frame());
            return true;
        }
        const bool down=type==SDL_EVENT_MOUSE_BUTTON_DOWN, up=type==SDL_EVENT_MOUSE_BUTTON_UP;
        if(!(down || up || type==SDL_EVENT_MOUSE_MOTION)) return false;
        const bool motion=type==SDL_EVENT_MOUSE_MOTION;
        if((motion?event.motion.which:event.button.which)==SDL_TOUCH_MOUSEID)return true;
        SDL_Event finger{};
        const auto place=[&](int64_t id) {
            finger.tfinger.fingerID=id;
            finger.tfinger.x=(motion?event.motion.x:event.button.x)/ui_input.logical_w;
            finger.tfinger.y=(motion?event.motion.y:event.button.y)/ui_input.logical_h;
            finger.type=motion?SDL_EVENT_FINGER_MOTION:down?SDL_EVENT_FINGER_DOWN:SDL_EVENT_FINGER_UP;
        };
        if(!motion) {
            const auto button=event.button.button;
            if(button!=SDL_BUTTON_LEFT && button!=SDL_BUTTON_RIGHT)return phone_battle;
            const bool second=button==SDL_BUTTON_RIGHT;
            phone_mouse[second]=down;
            const auto id=second?mouse_secondary:mouse_primary;
            place(id);
            if(phone_pin && !second){
                finger.tfinger.fingerID=mouse_secondary;
                phone_mouse[1]=down;phone_mouse[0]=false;
            } else if(up && !second && phone_ctrl && phone->stick_owned(mouse_primary)){
                phone_pin=true;return true;
            }
            const auto owned=finger.tfinger.fingerID;
            const touch::Point p{finger.tfinger.x*ui_input.w,finger.tfinger.y*ui_input.h};
            if(phone_battle){
                const bool hits=ui_input.mouse_target(event.button.x,event.button.y,lua.ui_frame())!=0;
                if(down && !hits && phone->down(owned,p,true))return true;
                if(up){
                    if(phone_pin && !second){phone_mouse[1]=false; if(phone->up(mouse_secondary))return true;}
                    else if(phone->up(owned))return true;
                }
            }
            ui_input.pointer(finger,lua.ui_frame());return true;
        }
        for(size_t i=0;i<phone_mouse.size();++i) if(phone_mouse[i]){
            const auto id=i?mouse_secondary:mouse_primary;place(id);
            const touch::Point p{finger.tfinger.x*ui_input.w,finger.tfinger.y*ui_input.h};
            if(!phone_battle || !phone->move(id,p))ui_input.pointer(finger,lua.ui_frame());
        }
        return true;
    };
    bool author_copy=false,author_shot=false;
    unsigned author_size=0;
    std::string author_title;
    bool fp_mouse_captured=false, fp_keys_captured=false, fp_escape_suppressed=false;
    bool fp_forward=false, fp_back=false, fp_left=false, fp_right=false, fp_jump=false;
    while (true) {
        const auto* fp_camera = lua.ui_frame().first_person ? &*lua.ui_frame().first_person : nullptr;
        if (!fp_camera) fp_escape_suppressed=false;
        const bool fp_focus = !hidden &&
            (SDL_GetWindowFlags(window.get()) & SDL_WINDOW_INPUT_FOCUS) != 0;
        const bool want_mouse_capture = fp_camera && fp_camera->capture_mouse && fp_focus &&
            !fp_escape_suppressed && !battle_input_owner && !look.manual;
        if (want_mouse_capture != fp_mouse_captured) {
            SDL_SetWindowRelativeMouseMode(window.get(), want_mouse_capture);
            fp_mouse_captured = want_mouse_capture;
            if (!want_mouse_capture) fp_forward=fp_back=fp_left=fp_right=fp_jump=false;
        }
        fp_keys_captured = fp_camera && fp_camera->capture_keys && fp_focus && !fp_escape_suppressed;
        if (!fp_keys_captured) fp_forward=fp_back=fp_left=fp_right=fp_jump=false;
        const bool accept_battle_buttons = authored_controls && native_frame &&
            visuals.active && !visuals.paused && native_frame->phase==WE_MATCH_FIGHTING &&
            !lua.ui_frame().block_battle_controls &&
            (physical_fixture || (!hidden && (SDL_GetWindowFlags(window.get()) & SDL_WINDOW_INPUT_FOCUS)));
        if (authored_controls && accept_battle_buttons!=battle_input_owner) {
            authored_controls->clear();
            double_tap.reset();
            clear_look();
            battle_input_owner=accept_battle_buttons;
        }
        const uint64_t work_start=timing ? SDL_GetTicksNS() : 0;
        ui_input.metrics(*window);
        ui_input.enable_preview(!visuals.active);
        ui_input.sync(lua.ui_frame());
        if(phone) {
            using touch::Mode;
            const auto author_pads=author_ui?lua.author_ui_touch_mode():0u;
            const bool playable=native_frame && visuals.active && !visuals.paused &&
                native_frame->phase==WE_MATCH_FIGHTING && !lua.ui_frame().block_battle_controls;
            const bool playing=playable || (author_pads && !lua.ui_frame().block_battle_controls);
            const auto mode=playing?(author_pads?
                (author_pads==3?Mode::online:author_pads==2?Mode::practice:Mode::versus):
                visuals.direct_seat?Mode::online:phone_flow && phone_flow->mode=="practice"?Mode::practice:Mode::versus):
                lua.ui_frame().hide_legacy && !lua.ui_frame().commands.empty()?Mode::count:
                visuals.paused?Mode::paused:visuals.active?Mode::result:Mode::menu;
            if(playing!=phone_battle){phone_mouse={};phone_pin=false;phone_directions=0;}
            phone_battle=playing;
            phone->place(mode,ui_input.w,ui_input.h,{ui_input.insets.left,ui_input.insets.top,ui_input.insets.right,ui_input.insets.bottom});
        }
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (author_ui && event.type==SDL_EVENT_KEY_DOWN && !event.key.repeat) {
                switch(event.key.scancode) {
                case SDL_SCANCODE_LEFT: controls.left=true;continue;
                case SDL_SCANCODE_RIGHT: controls.right=true;continue;
                case SDL_SCANCODE_UP: controls.up=true;continue;
                case SDL_SCANCODE_DOWN: controls.down=true;continue;
                case SDL_SCANCODE_ESCAPE: controls.back=true;continue;
                case SDL_SCANCODE_R: controls.restart=true;continue;
                case SDL_SCANCODE_F6:
                    if (phone_layout) {
                        if (phone) phone.reset(); else phone.emplace(*phone_layout);
                        phone_mouse={};phone_pin=false;phone_ctrl=false;phone_directions=0;phone_battle=false;
                        ui_input.focus_lost();
                        author_title.clear();
                    }
                    continue;
                case SDL_SCANCODE_F7: {
                    const std::array<std::array<int,2>,3> sizes{{{1280,720},{960,540},{1366,640}}};
                    author_size=(author_size+1)%static_cast<unsigned>(sizes.size());
                    SDL_SetWindowSize(window.get(),sizes[author_size][0],sizes[author_size][1]);
                    continue;
                }
                case SDL_SCANCODE_F8: author_copy=true;continue;
                case SDL_SCANCODE_F9:
                    if (!author_ui->output.empty()) author_shot=true;
                    else std::cout << "WATERENGINE_UI_PREVIEW_NO_OUTPUT: use --ui-output\n";
                    continue;
                default:break;
                }
            }
            if (event.type==SDL_EVENT_WINDOW_RESIZED || event.type==SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED)
                ui_input.metrics(*window);
            if(phone && !hidden && route_phone(event,false)) continue;
            if (fp_camera && fp_focus) {
                if (event.type==SDL_EVENT_MOUSE_BUTTON_DOWN && fp_escape_suppressed &&
                    event.button.button==SDL_BUTTON_LEFT) {
                    fp_escape_suppressed=false;
                }
                if ((event.type==SDL_EVENT_KEY_DOWN || event.type==SDL_EVENT_KEY_UP) &&
                    (fp_mouse_captured || fp_keys_captured)) {
                    const bool down=event.type==SDL_EVENT_KEY_DOWN;
                    if (event.key.scancode==SDL_SCANCODE_ESCAPE) {
                        fp_escape_suppressed=true;
                        fp_mouse_captured=fp_keys_captured=false;
                        fp_forward=fp_back=fp_left=fp_right=fp_jump=false;
                        SDL_SetWindowRelativeMouseMode(window.get(),false);
                        continue;
                    }
                    if (fp_keys_captured) {
                        switch (event.key.scancode) {
                        case SDL_SCANCODE_W: case SDL_SCANCODE_UP: fp_forward=down; continue;
                        case SDL_SCANCODE_S: case SDL_SCANCODE_DOWN: fp_back=down; continue;
                        case SDL_SCANCODE_A: case SDL_SCANCODE_LEFT: fp_left=down; continue;
                        case SDL_SCANCODE_D: case SDL_SCANCODE_RIGHT: fp_right=down; continue;
                        case SDL_SCANCODE_SPACE: fp_jump=down; continue;
                        default: break;
                        }
                    }
                }
                if (fp_mouse_captured && event.type==SDL_EVENT_MOUSE_MOTION) {
                    if (event.motion.which!=SDL_TOUCH_MOUSEID &&
                        std::isfinite(event.motion.xrel) && std::isfinite(event.motion.yrel)) {
                        controls.look_dx += event.motion.xrel;
                        controls.look_dy += event.motion.yrel;
                    }
                    continue;
                }
            }
            if ((!hidden || !physical_fixture) && route_authored_event(event,false)) continue;
            if (flow && !hidden) {
                gamepads.lifecycle(event);
                if (ui_input.pointer(event,lua.ui_frame())) continue;
                if (event.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN) switch(event.gbutton.button) {
                case SDL_GAMEPAD_BUTTON_DPAD_UP: navigation(Direction::up,controls.up); break;
                case SDL_GAMEPAD_BUTTON_DPAD_DOWN: navigation(Direction::down,controls.down); break;
                case SDL_GAMEPAD_BUTTON_DPAD_LEFT: navigation(Direction::left,controls.left); break;
                case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: navigation(Direction::right,controls.right); break;
                case SDL_GAMEPAD_BUTTON_SOUTH: confirm(); break;
                case SDL_GAMEPAD_BUTTON_EAST: case SDL_GAMEPAD_BUTTON_START: controls.back=true; break;
                default: break;
                }
            }
            if (flow && event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT) {
                    int px = 0, py = 0, lw = 0, lh = 0;
                    SDL_GetWindowSizeInPixels(window.get(), &px, &py);
                    SDL_GetWindowSize(window.get(), &lw, &lh);
                    if (lw > 0 && lh > 0 && px > 0 && py > 0) {
                        if (!lua.ui_frame().commands.empty()) continue;
                        const auto hit = HudOverlay::hitTestMenuItem(px, py,
                            event.button.x * px / lw, event.button.y * py / lh,
                            copy_hud(lua.hud_state(), lua.runner_menu(), lua.ui_frame()).menu);
                        if (hit >= 0) controls.menu_item = uint32_t(hit + 1);
                        else if (flow && !lua.runner_menu().rows.empty()) controls.confirm = false;
                    }
            }
            if (event.type==SDL_EVENT_KEY_DOWN && !event.key.repeat && event.key.key==SDLK_F10) {
                show_fps=!show_fps;
                reset_fps();
                continue;
            }
            if (event.type==SDL_EVENT_WINDOW_MINIMIZED || event.type==SDL_EVENT_WINDOW_RESTORED)
                reset_fps();
            if ((native_frame || flow) && event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
                buttons = {};
                controls = {};
                if (authored_controls) authored_controls->clear();
                double_tap.reset();
                battle_input_owner=false;
                left_mouse_owned_by_ui=false;
                fp_mouse_captured=fp_keys_captured=false;
                fp_forward=fp_back=fp_left=fp_right=fp_jump=false;
                if (SDL_GetWindowRelativeMouseMode(window.get())) SDL_SetWindowRelativeMouseMode(window.get(),false);
                clear_look();
                if(phone){phone->clear();phone_mouse={};phone_pin=phone_ctrl=false;phone_directions=0;}
                ui_input.focus_lost();
            }
            if ((native_frame || flow) && (event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP)) {
                const bool down = event.type == SDL_EVENT_KEY_DOWN;
                route_ui_keyboard(event);
                if (!authored_controls) switch (event.key.scancode) {
                    case SDL_SCANCODE_J: buttons.update(1, down); break;
                    case SDL_SCANCODE_K: buttons.update(2, down); break;
                    case SDL_SCANCODE_L: buttons.update(4, down); break;
                    case SDL_SCANCODE_LSHIFT: buttons.update(8, down); break;
                    case SDL_SCANCODE_R: if (down && !event.key.repeat) controls.restart = true; break;
                    default: break;
                }
            }
            if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED ||
                (!flow && event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE)) {
                if (hidden) return {frames, "window closed before completing verification"};
                return {frames, {}};
            }
        }
        const auto start = SDL_GetTicksNS();
        if (smoke && start - launched > 5'000'000'000ULL) {
            return {frames, "desktop smoke frame timed out"};
        }
        if (single_replay_step && start - capture_progress > 20'000'000'000ULL)
            return {frames, "replay stopped advancing"};
        elapsed = single_replay_step ? (awaiting_capture_submission ? 0 : tick_ns)
            : replay_done ? tick_ns * 4 : std::min(elapsed + start - previous, tick_ns * 4);
        previous = start;
        int w = 0, h = 0;
        if (!SDL_GetWindowSizeInPixels(window.get(), &w, &h)) return {frames, SDL_GetError()};
        if (w <= 0 || h <= 0 || (SDL_GetWindowFlags(window.get()) & SDL_WINDOW_MINIMIZED)) {
            audio.minimized(true);
            SDL_Delay(20);
            elapsed = 0;
            continue;
        }
        audio.minimized(false);
        while (elapsed >= tick_ns && (!replay_done || !*replay_done)) {
            const auto* keys = SDL_GetKeyboardState(nullptr);
            const bool focused = native_frame && keys && (SDL_GetWindowFlags(window.get()) & SDL_WINDOW_INPUT_FOCUS);
            const auto x = focused ? int8_t(120 * (int(keys[SDL_SCANCODE_D]) - int(keys[SDL_SCANCODE_A]))) : int8_t(0);
            const auto z = focused ? int8_t(120 * (int(keys[SDL_SCANCODE_S]) - int(keys[SDL_SCANCODE_W]))) : int8_t(0);
            if (physical_fixture) {
                for (;physical_cursor<capture->physical.size() && capture->physical[physical_cursor].step==replay_steps;
                        ++physical_cursor) {
                    const auto& command=capture->physical[physical_cursor];
                    using Kind=RunnerPhysicalEvent::Kind;
                    SDL_Event e{};
                    if (command.kind==Kind::look) {
                        e.type=SDL_EVENT_MOUSE_MOTION; e.motion.xrel=command.x; e.motion.yrel=command.y;
                    } else if (command.kind==Kind::wheel) {
                        e.type=SDL_EVENT_MOUSE_WHEEL; e.wheel.y=command.y;
                        e.wheel.mouse_x=command.wheel_pos[0]*ui_input.logical_w*.0001f;
                        e.wheel.mouse_y=command.wheel_pos[1]*ui_input.logical_h*.0001f;
                    } else {
                        const auto key=physical_id(command.key);
                        const bool down=command.kind==Kind::press;
                        if (key>=512) {
                            e.type=down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
                            e.button.button=Uint8(key-511);
                            e.button.x=command.x*ui_input.logical_w*.0001f;
                            e.button.y=command.y*ui_input.logical_h*.0001f;
                        } else {
                            e.type=down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
                            e.key.scancode=SDL_Scancode(key);
                        }
                    }
                    // Exact live routing, no OS events/cursor changes.
                    if (!route_phone(e,true) && !route_authored_event(e,true)) {
                        if (e.type==SDL_EVENT_KEY_DOWN) route_ui_keyboard(e);
                        else if (!battle_input_owner || e.type==SDL_EVENT_MOUSE_WHEEL) ui_input.pointer(e,lua.ui_frame());
                    }
                }
            }
            auto at = buttons.consume(x,z);
            if (authored_controls) {
                at=authored_controls->consume(0,0);
                const auto move=[&](int direction){return int(bool(at.held&(move_axis_first<<direction)));};
                at.x=int8_t((move(1)-move(0))*120);
                at.z=int8_t((move(3)-move(2))*120); // default world axes, W is -Z
                look.strafe=at.x!=0;
                if (battle_input_owner && project && project->local_seat_camera(visuals.level)) {
                    const auto world=project->camera_relative_axes(at.x,int8_t(-at.z));
                    at.x=world[0]; at.z=world[1];
                }
                const auto expose_local=[&](uint16_t raw) {
                    auto logical=uint16_t(raw&match_action_bits);
                    for (size_t dir=0;dir<desktop_controls->direction_buttons.size();++dir)
                        if (raw&(move_axis_first<<dir)) logical|=desktop_controls->direction_buttons[dir];
                    return logical;
                };
                at.held=expose_local(at.held);
                at.pressed=expose_local(at.pressed);
                at.released=expose_local(at.released);
            }
            const auto tap=double_tap.drain();
            ++double_tap_tick;
            we_match_input_v1 input{at.x, at.z, at.held, uint16_t(at.pressed|tap), uint16_t(at.released|tap)};
            const auto phase = native_frame ? native_frame->phase : 0;
            const auto round = native_frame ? native_frame->round : 0;
            const bool pointer_fixture=capture && !capture->pointers.empty();
            if (pointer_fixture) {
                using Kind=RunnerReplayPointer::Kind;
                while (pointer_cursor<capture->pointers.size() && capture->pointers[pointer_cursor].step==replay_steps) {
                    const auto& p=capture->pointers[pointer_cursor++];
                    SDL_Event e{};
                    const auto scrolls_before=ui_input.scrolls;
                    if (p.kind==Kind::key_up) { navigation(Direction::up,controls.up); continue; }
                    if (p.kind==Kind::key_down) { navigation(Direction::down,controls.down); continue; }
                    if (p.kind==Kind::key_left) { navigation(Direction::left,controls.left); continue; }
                    if (p.kind==Kind::key_right) { navigation(Direction::right,controls.right); continue; }
                    if (p.kind==Kind::key_tab) { ui_input.focus_direction(lua.ui_frame(),Direction::next); continue; }
                    if (p.kind==Kind::key_confirm) { confirm(); continue; }
                    if (p.kind==Kind::wheel) {
                        e.type=SDL_EVENT_MOUSE_WHEEL;
                        e.wheel.mouse_x=p.x*ui_input.logical_w*.0001f;
                        e.wheel.mouse_y=p.y*ui_input.logical_h*.0001f;
                        e.wheel.x=p.wheel_x; e.wheel.y=p.wheel_y;
                    } else if (p.kind==Kind::touch_down || p.kind==Kind::touch_up || p.kind==Kind::touch_move) {
                        e.type=p.kind==Kind::touch_down ? SDL_EVENT_FINGER_DOWN :
                            p.kind==Kind::touch_up ? SDL_EVENT_FINGER_UP : SDL_EVENT_FINGER_MOTION;
                        e.tfinger.fingerID=p.finger;
                        e.tfinger.x=p.x*.0001f;
                        e.tfinger.y=p.y*.0001f;
                    } else if (p.kind==Kind::move) {
                        e.type=SDL_EVENT_MOUSE_MOTION;
                        e.motion.x=p.x*ui_input.logical_w*.0001f;
                        e.motion.y=p.y*ui_input.logical_h*.0001f;
                    } else {
                        e.type=p.kind==Kind::down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
                        e.button.button=SDL_BUTTON_LEFT;
                        e.button.x=p.x*ui_input.logical_w*.0001f;
                        e.button.y=p.y*ui_input.logical_h*.0001f;
                    }
                    if(!route_phone(e,true))ui_input.pointer(e,lua.ui_frame()); // exact live routing; no OS injection
                    if (ui_input.scrolls!=scrolls_before) std::cout << "RUNNER_UI_SCROLL step=" << replay_steps
                        << " count=" << ui_input.scrolls << '\n';
                }
            }
            if (flow && (!hidden || pointer_fixture || physical_fixture)) ui_input.apply(controls);
            if ((pointer_fixture || physical_fixture) && controls.ui_event) std::cout << "RUNNER_UI_EDGE step=" << replay_steps
                << " kind=" << uint32_t(controls.ui_event->kind) << " id=" << controls.ui_event->id << '\n';
            if (pointer_fixture) for (const auto& p:controls.preview_pointer)
                std::cout << "RUNNER_PREVIEW_POINTER step=" << replay_steps << " kind=" << int(p.kind)
                          << " touch=" << p.touch << " x=" << p.x << " y=" << p.y
                          << " dx=" << p.dx << " dy=" << p.dy << " wheel=" << p.wheel << '\n';
            if (physical_fixture) std::cout << "RUNNER_PHYSICAL_INPUT step=" << replay_steps
                << " owner=" << battle_input_owner << " x=" << int(at.x) << " z=" << int(at.z)
                << " held=" << at.held << " pressed=" << at.pressed << " released=" << at.released << '\n';
            if(phone) {
                const auto v=phone->take();
                controls.up|=bool(v.nav&1u);controls.down|=bool(v.nav&2u);
                controls.left|=bool(v.nav&4u);controls.right|=bool(v.nav&8u);
                controls.confirm|=bool(v.nav&16u);controls.back|=bool(v.nav&32u);controls.restart|=bool(v.nav&64u);
                if(phone_battle && (!hidden || pointer_fixture || physical_fixture)){
                    input={v.x,v.z,v.held,v.pressed,v.released};
                    if(project && project->local_seat_camera(visuals.level)){
                        const auto world=project->camera_relative_axes(int8_t(v.x),int8_t(-v.z));
                        input.x=world[0]; input.z=world[1];
                        look.dx+=v.dx;look.dy+=v.dy;look.notches+=v.notches;
                        look.strafe=v.x!=0;
                    }
                    if(desktop_controls){
                        const auto& d=desktop_controls->direction_buttons;
                        const unsigned axes=(v.x<-24?d[0]:0)|(v.x>24?d[1]:0)|(v.z<-24?d[2]:0)|(v.z>24?d[3]:0);
                        input.held|=axes;input.pressed|=axes&~phone_directions;
                        input.released|=phone_directions&~axes;phone_directions=axes;
                    }
                    if(capture)std::cout<<"RUNNER_TOUCH_SAMPLE step="<<replay_steps
                        <<" local_x="<<v.x<<" local_z="<<v.z<<" world_x="<<input.x<<" world_z="<<input.z
                        <<" held="<<input.held<<" pressed="<<input.pressed<<" released="<<input.released
                        <<" pinch="<<v.notches<<'\n';
                } else if(!phone_battle) input={};
            }
            auto routed=(focused || (flow && !hidden) || pointer_fixture || physical_fixture) ? controls : waterengine::script::RunnerInput{};
            routed.move_forward = fp_keys_captured && fp_forward;
            routed.move_back = fp_keys_captured && fp_back;
            routed.move_left = fp_keys_captured && fp_left;
            routed.move_right = fp_keys_captured && fp_right;
            routed.jump = fp_keys_captured && fp_jump;
            // Asset readiness is independent of window focus or a device input.
            if (flow && project && !visuals.active) {
                routed.preview_visible_fighter=project->preview_visible_fighter();
                routed.preview_failed_fighter=project->preview_failed_fighter();
            }
            if(phone)routed.touch_preview=true;
            if (flow && !phone) routed.desktop_window=desktop_display.snapshot(*window);
            tick(input, routed);
            if (!author_ui && flow && !phone && desktop_display.apply(*window,lua.ui_frame().desktop_window)) {
                ui_input.metrics(*window);
                if (ui_input.w>0 && ui_input.h>0) { w=ui_input.w; h=ui_input.h; }
            }
            ui_input.sync(lua.ui_frame());
            if (single_replay_step) {
                awaiting_capture_submission = true;
                ++replay_steps;
                capture_progress = SDL_GetTicksNS();
            }
            audio.state(visuals,native_frame,lua.audio_mix());
            audio.apply_layers(lua);
            audio.apply_filter(lua);
            audio.apply_music(lua);
            audio.stage_story(lua.ui_frame(),visuals.active);
            if (project) {
                if (visuals.active) {
                    project->tick(visuals,*native_frame,input,lua,audio);
                    if (!visuals.paused && !project->world_frozen()) {
                        auto this_look=lua.ui_frame().block_battle_controls
                            ? waterengine::runner::SeatFollowInput{} : look;
                        this_look.manual |= this_look.dx!=0 || this_look.dy!=0;
                        this_look.look_scale=lua.camera_look_scale();
                        project->advance_seat_follow(*native_frame,this_look,visuals.pose);
                    }
                } else if (!project->preview(lua.ui_frame())) project->deactivate();
                project->apply_fabric(lua.ui_frame().material_fabric);
                look.dx=look.dy=look.notches=0;
                project->consume_presentation(lua,visuals.active,audio.new_tick());
            } else {
                lua.clear_vfx_spawns();
                lua.clear_camera_cue();
            }
            audio.drain(lua,visuals.offline_duel_intro_locked);
            if (hidden) {
                std::array<float,800> samples{};
                audio.sample(samples);
                if (wave) {
                    const auto step=replay_steps-1;
                    if (step>=capture->first_step && (step-capture->first_step)/capture->stride<capture->max_images)
                        wave->append(samples);
                }
            }
            controls = {};
            elapsed -= tick_ns;
            if (replay_done && native_frame && (phase != native_frame->phase || round != native_frame->round)) break;
        }
        if (screen) *screen = {};
        if(project && (visuals.active || project->preview_active())) project->ambient_decoration();
        if (project && visuals.active) {
            const auto alpha=(replay_done || smoke || visuals.paused) ? 1. : double(elapsed)/double(tick_ns);
            project->battle_camera(*render.camera_view,*native_frame,w,h,screen,lua.ui_frame().scale_mode,alpha);
            project->feedback(visuals,*native_frame);
        } else if (project && project->preview_active()) {
            project->preview_camera(*render.camera_view,w,h);
            project->preview_feedback();
        } else if (native_frame && visuals.active) update_arena(render, *native_frame, w, h);
        // Follow the final camera even during a capture's non-painting steps,
        // so an entry boundary and exit margin cannot depend on readback range.
        if (project) {
            project->update_reflection_probe(*render.camera_view);
            project->update_world_style(*render.camera_view,!visuals.active&&project->preview_active());
            project->update_world_cards(*render.camera_view,unsigned(w),unsigned(h),!visuals.active&&project->preview_active());
            project->update_cloud_sea(*render.camera_view,!visuals.active&&project->preview_active());
        }
        audio.pump();
        const auto step = replay_steps ? replay_steps - 1 : 0;
        // Advance gameplay, poses, UI/projections and the camera for every replay step;
        // the user asked for pixels only inside the specified range.
        // An adaptive visual review needs GPU history, not only the last
        // twelve paint calls. Keep the old fast-forward for fixed/native views.
        if (capture && (!project || !project->world_gpu_budget_enabled()) &&
            capture->first_step > 12 && step < capture->first_step - 12) {
            awaiting_capture_submission = false;
            if (step % 4 == 0) engine.flushAndWait(); // drain skeletal/scene updates even without a render submission
            if (replay_done && *replay_done) return {frames, "capture range starts after end of replay"};
            continue;
        }
        auto authored_hud=copy_hud(lua.hud_state(),lua.runner_menu(),lua.ui_frame());
        if(project && !visuals.active)authored_hud.cinema_black=project->cinema_black();
        for (const auto& cmd : authored_hud.authored_ui.commands) {
            if (cmd.kind != waterengine::script::UiCommand::Kind::image) continue;
            if (const auto handle = waterengine::script::ui_text_texture_handle(cmd.asset)) {
                if (const auto* slot = lua.text_texture(*handle))
                    authored_hud.text_texture_versions[*handle] = slot->version;
            }
        }
        // Resolve purely visual anchors after this rendered pose and camera.
        // Updating Lua again here would replay gameplay side effects and input.
        auto& ui_commands=authored_hud.authored_ui.commands;
        const auto standin=authored_hud.authored_ui.preview_standin;
        if (standin && standin<=ui_commands.size()) {
            const float opacity=project && !visuals.active ? project->preview_standin_opacity() : 0.f;
            auto it=ui_commands.begin()+(standin-1);
            if (opacity<=0.f) ui_commands.erase(it);
            else it->color=(it->color & 0xffffff00u) | uint32_t(std::lround(float(it->color & 255u)*opacity));
        }
        if (std::any_of(ui_commands.begin(),ui_commands.end(),[](const auto& cmd){return cmd.head_seat != 0;})) {
            const auto viewport=waterengine::ui::authored_viewport(w,h,authored_hud.authored_ui.scale_mode);
            const auto top_left=HudOverlay::screenToAuthoredUi(w,h,0.f,0.f,authored_hud.authored_ui.scale_mode);
            const auto bottom_right=HudOverlay::screenToAuthoredUi(w,h,float(w),float(h),authored_hud.authored_ui.scale_mode);
            const bool verify_anchor=capture && step>=capture->first_step &&
                (step-capture->first_step)/capture->stride<capture->max_images;
            const auto fade=[](uint32_t rgba,float opacity) {
                return (rgba & 0xffffff00u) | uint32_t(std::lround(float(rgba & 255u)*opacity));
            };
            std::erase_if(ui_commands,[&](auto& cmd){
                if (!cmd.head_seat) return false;
                const auto seat=cmd.head_seat-1u;
                if (!screen || seat>=screen->head.size() || !screen->head[seat] ||
                    !screen->head_visible_depth[seat]) {
                    if (verify_anchor) std::cout << "RUNNER_HEAD_UI step=" << step << " seat=" << cmd.head_seat
                        << " hidden=depth\n";
                    return true;
                }
                const auto head=*screen->head[seat];
                const auto distance=std::min({head.x-top_left[0],bottom_right[0]-head.x,
                    head.y-top_left[1],bottom_right[1]-head.y});
                if (distance<=0.f) {
                    if (verify_anchor) std::cout << "RUNNER_HEAD_UI step=" << step << " seat=" << cmd.head_seat
                        << " hidden=edge\n";
                    return true;
                }
                const auto edge=std::clamp(distance*viewport.scale/44.f,0.f,1.f);
                const auto opacity=edge*edge*(3.f-2.f*edge);
                cmd.x+=head.x;
                cmd.y+=head.y;
                cmd.color=fade(cmd.color,opacity);
                for (auto* color : {&cmd.to,&cmd.stroke,&cmd.fill_to}) {
                    if (*color) **color=fade(**color,opacity);
                }
                if (verify_anchor) std::cout << "RUNNER_HEAD_UI step=" << step << " seat=" << cmd.head_seat
                    << " anchor=" << head.x << ',' << head.y << " placed=" << cmd.x << ',' << cmd.y
                    << " size=" << cmd.w << ',' << cmd.h << " opacity=" << opacity << '\n';
                return false;
            });
        }
        authored_hud.authored_insets=ui_input.insets;
        authored_hud.authored_input=ui_input.state;
        if (project && w > 0 && h > 0) {
            uint32_t flash_rgb = 0; float flash_alpha = 0.f;
            if (project->screen_flash(flash_rgb, flash_alpha)) {
                using Command = waterengine::script::UiCommand;
                Command flash;
                flash.kind = Command::Kind::rect;
                flash.space = Command::Space::viewport;
                flash.x = 0; flash.y = 0; flash.w = float(w); flash.h = float(h);
                flash.color = (flash_rgb << 8) | uint32_t(std::clamp(flash_alpha, 0.f, 1.f) * 255.f + .5f);
                authored_hud.authored_ui.commands.push_back(flash);
            }
        }
        if(phone && w>0 && h>0){
            using Command=waterengine::script::UiCommand;
            const float sx=1280.f/w,sy=720.f/h;
            const auto add=[&](touch::Point c,float r,int64_t rgba,bool thumb=false){
                Command b;
                b.x=(c.x-r)*sx;b.y=(c.y-r)*sy;b.w=2*r*sx;b.h=2*r*sy;
                b.radius=r*std::min(sx,sy);b.space=Command::Space::viewport;b.color=uint32_t(rgba);
                b.stroke=thumb?0xCFE9F0D5u:0x9DB9DABE;
                authored_hud.authored_ui.commands.push_back(b);
            };
            constexpr std::array labels={"","A","B","C","DASH","JUMP","UP","DOWN","LEFT","RIGHT","OK","PAUSE","RESET"};
            for(size_t i=0;i<phone->pads().size();++i){
                const auto& p=phone->pads()[i];
                const auto center=phone->center(i);
                const bool pressed=phone->active(i), movement=p.action==touch::Action::move;
                const bool icon=!p.icon.empty() && presentation && presentation->ui_images.contains(std::string(p.icon));
                add(center,p.radius,pressed?0x276871D7u:0x10213CB8u);
                if(icon){
                    const auto r=p.radius*(movement?.89f:.78f);
                    Command image; image.kind=Command::Kind::image;image.space=Command::Space::viewport;
                    image.x=(center.x-r)*sx;image.y=(center.y-r)*sy;image.w=2*r*sx;image.h=2*r*sy;
                    image.asset=p.icon;image.color=pressed?0xFFF4DDFFu:0xFFFFFFFFu;
                    authored_hud.authored_ui.commands.push_back(std::move(image));
                }
                if(movement) {
                    const auto t=phone->stick();
                    const float knob=phone_layout->floating?.267f:.39f;
                    const float travel=phone_layout->floating?1.f:.65f;
                    add({center.x+travel*t.x,center.y+travel*t.y},p.radius*knob,
                        pressed?0xBCF2EACCu:0x7AB6D6CFu,true);
                }else if(!icon){
                    Command text;text.kind=Command::Kind::text;text.align=Command::Align::center;
                    text.x=(center.x-p.radius)*sx;text.y=(center.y-p.radius*.42f)*sy;
                    text.w=2*p.radius*sx;text.h=.98f*p.radius*sy;
                    text.size=std::min(24.f,0.49f*p.radius*sy);text.color=0xE0EFFBFFu;
                    text.space=Command::Space::viewport;
                    text.text=labels[unsigned(p.action)];
                    authored_hud.authored_ui.commands.push_back(std::move(text));
                }
            }
        }
        render.hud.update(engine,w,h,authored_hud,&lua.text_textures());
        auto& renderer = *render.renderer;
        if (applied_fps!=lua.frame_rate_visible()) {
            applied_fps=lua.frame_rate_visible();
            show_fps=applied_fps.value_or(frame_rate_overlay) && !author_ui;
            reset_fps();
        }
        const bool show_ping=!author_ui && visuals.active && visuals.direct_seat && visuals.direct_rtt_us;
        const bool show_performance=show_fps || show_ping;
        if (paced_fps_replay && sampled_ping!=show_ping) {
            sampled_ping=show_ping;
            std::cout << "RUNNER_PLAYER_PING visible=" << show_ping << " seat=" << visuals.direct_seat
                      << " rtt_us=" << visuals.direct_rtt_us << '\n';
        }
        if (show_performance) {
            if (!fps_badge_ready) {
                if (!render.performance_badge.init(engine,std::string(base)+"hud_overlay.filamat"))
                    return {frames,"cannot initialize performance overlay"};
                fps_badge_ready=true;
            }
            const auto now=SDL_GetTicksNS();
            if(show_fps && sample_fps && (fps_poll==0 || now-fps_poll>=100'000'000)) {
                fps_poll=now;
                auto history=renderer.getFrameInfoHistory(16);
                std::sort(history.begin(),history.end(),[](const auto& a,const auto& b) {return a.frameId<b.frameId;});
                for(const auto& f:history) {
                    display_fps.add(f.frameId,f.displayPresent,now);
                    gpu_fps.add(f.frameId,f.gpuFrameComplete,now);
                }
            }
            if(show_fps && sample_fps && (fps_refresh==0 || now-fps_refresh>=500'000'000)) {
                fps_refresh=now;
                auto s=display_fps.summary(now);
                const char* source="display_present";
                const auto on_screen=display_fps.recent_rate(now);
                const auto player_rate=on_screen>0 ? on_screen : submitted_fps.recent_rate(now);
                display_rate=static_cast<unsigned>(std::clamp(std::round(player_rate),0.,9999.));
                if(!s.samples) {s=gpu_fps.summary(now);source="gpu_complete";}
                if(!s.samples) {s=submitted_fps.summary(now);source="submitted";}
                if(s.samples) {
                    if(paced_fps_replay) std::cout << "RUNNER_FPS source=" << source
                        << " step=" << step << " frames=" << frames << " page="
                        << (visuals.active?"battle":lua.ui_frame().preview_fighter?"selection":"menu")
                        << " level=" << (visuals.active?visuals.level:lua.ui_frame().preview_arena)
                        << " w=" << w << " h=" << h << " samples=" << s.samples
                        << " fps=" << s.fps << " p95_ms=" << s.p95_ms << " worst_ms=" << s.worst_ms
                        << " player_fps=" << display_rate << " player_source="
                        << (on_screen>0 ? "display_present" : player_rate>0 ? "submitted" : "none") << '\n';
                }
            }
            std::wstring badge;
            if (show_fps) badge=display_rate ? std::to_wstring(display_rate)+L" FPS" : L"-- FPS";
            if (show_ping) {
                if (!badge.empty()) badge+=L"    ";
                const auto& lang=lua.ui_frame().locale;
                badge+=lang.starts_with("zh") ? L"延迟 " : lang.starts_with("ja") ? L"遅延 " : L"Ping ";
                badge+=visuals.direct_rtt_us<1000 ? L"<1 ms" : std::to_wstring((visuals.direct_rtt_us+500ULL)/1000)+L" ms";
            }
            const float ui_scale=std::clamp(std::min(w/1280.f,h/720.f),.62f,1.7f);
            const auto safe=HudOverlay::computeSafeArea(w,h);
            const int bw=std::clamp(int((show_fps && show_ping ? 218 : show_ping ? 132 : 86)*ui_scale),1,
                std::max(1,w-safe.left-safe.right-12));
            const int bh=std::clamp(int(32*ui_scale),1,h);
            const int left=std::max(0,w-safe.right-bw-8);
            const int bottom=std::clamp(h-safe.top-int(62*ui_scale)-bh,0,h-bh);
            render.performance_badge.updatePerformanceBadge(engine,left,bottom,bw,bh,badge.c_str());
        }
        const bool plate_frame=project && project->prepare_plate_frame(w,h);
        if (project && !plate_frame) project->prepare_water(*render.camera_view,w,h);
        if (project && !plate_frame && project->check_object_exposure_before_frame()) {
            clear.clearColor=project->background();
            renderer.setClearOptions(clear);
            project->capture_object_exposure_before_frame(renderer,w,h);
        }
        if (renderer.beginFrame(render.swap)) {
            render.view->setViewport({0, 0, static_cast<uint32_t>(w), static_cast<uint32_t>(h)});
            const bool startup_pending=project && native_frame && visuals.direct_startup.has_value();
            const auto startup_now=startup_pending?static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count()):0;
            const bool startup=startup_pending && project->paint_direct_startup(visuals,*native_frame,startup_now);
            if (project) clear.clearColor = project->background();
            renderer.setClearOptions(clear);
            if (project) project->update_world_gpu_budget(renderer,frames+1,w,h);
            if (project && !plate_frame) project->prepare_effect_depth(renderer,*render.camera_view,w,h);
            if (project) project->render_scene(renderer,*render.camera_view,w,h);
            else renderer.render(render.view);
            const auto& scale=render.view->getDynamicResolutionOptions();
            if (scale.enabled || shown_world_scale) {
                const auto actual=render.view->getLastDynamicResolutionScale();
                const int x=std::lround((scale.enabled ? actual.x : 1.f)*10000.f);
                const int y=std::lround((scale.enabled ? actual.y : 1.f)*10000.f);
                const int requested=std::lround((scale.enabled ? scale.minScale.x : 1.f)*100.f);
                const bool fsr=scale.enabled && scale.quality==QualityLevel::HIGH;
                const std::array<int,6> row{requested,x,y,fsr,w,h};
                if (!shown_world_scale || *shown_world_scale!=row) {
                    shown_world_scale=row;
                    std::cout << "RUNNER_WORLD_SCALE requested_percent=" << requested
                              << " scale_bp=" << x << ',' << y
                              << " upscaler=" << (!scale.enabled ? "none" : fsr ? "fsr1" : "bilinear")
                              << " output=" << w << 'x' << h << " ui=native\n";
                }
            }
            render.hud.render(renderer);
            if(show_performance) render.performance_badge.render(renderer);
            if (author_ui) {
                const std::string shown=lua.author_ui_label();
                if (shown!=author_title) {
                    author_title=shown;
                    SDL_SetWindowTitle(window.get(),(title+" | UI Preview | "+shown+
                        (phone?" | Touch":" | Desktop")+
                        "   [Esc index / arrows / F6 touch / F7 size / F8 copy / F9 shot]").c_str());
                }
                if (author_copy || author_shot) {
                    std::string text="UI review: "+title+" | "+shown+
                        "\nLayout: "+lua.ui_frame().layout_id+
                        " | "+std::to_string(w)+"x"+std::to_string(h)+
                        " | "+(phone?"Windows touch preview":"Windows desktop")+
                        " | Build: "+(author_ui->review_build.empty()?"unlabelled":author_ui->review_build);
                    if (author_shot) {
                        const auto now=std::chrono::system_clock::now().time_since_epoch();
                        const auto stamp=std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
                        const auto filename="ui-"+std::to_string(stamp)+"-"+std::to_string(frames)+".png";
                        const auto path=author_ui->output/filename;
                        std::error_code error;
                        if (std::filesystem::exists(path,error) || error)
                            return {frames,"could not allocate the UI preview screenshot"};
                        if (!capture_frame(engine,renderer,w,h,path))
                            return {frames, std::string("could not write UI preview image: ")+SDL_GetError()};
                        text+="\nScreenshot: "+filename;
                        std::cout << "WATERENGINE_UI_PREVIEW_SCREENSHOT " << filename << '\n';
                    }
                    if (!SDL_SetClipboardText(text.c_str()))
                        std::cerr << "WATERENGINE_UI_PREVIEW_CLIPBOARD " << SDL_GetError() << '\n';
                    author_copy=false;
                }
            }
            bool screenshot_taken=false;
            if (auto shot=lua.take_screenshot_request()) {
                const auto style=lua.take_screenshot_style();
                std::error_code shot_ec;
                const auto directory=std::filesystem::u8path(lua.save_root())/"screenshots";
                if (lua.save_root().empty()) shot_ec=std::make_error_code(std::errc::invalid_argument);
                else std::filesystem::create_directories(directory,shot_ec);
                const auto path=directory/std::filesystem::path(*shot);
                int shot_w=w, shot_h=h;
                if (shot_ec) {
                    std::cerr << "RUNNER_SCREENSHOT_FAIL name=" << *shot << " reason=save_directory\n";
                } else if (!capture_frame(engine,renderer,w,h,path,style.framed?&style:nullptr,&shot_w,&shot_h)) {
                    std::cerr << "RUNNER_SCREENSHOT_FAIL name=" << *shot
                              << " reason=" << SDL_GetError() << '\n';
                } else {
                    const auto shown=path.u8string();
                    std::cout << "RUNNER_SCREENSHOT_OK name=" << *shot << " path="
                              << std::string(shown.begin(),shown.end()) << " size=" << shot_w << 'x' << shot_h
                              << " framed=" << int(style.framed) << '\n';
                }
                screenshot_taken=true;
            }
            if (author_shot) {
                author_shot=false; // capture_frame already ended the frame.
            } else if (screenshot_taken) {
                // capture_frame already read pixels and ended the frame.
            } else if (capture && step >= capture->first_step && captured < capture->max_images &&
                (step - capture->first_step) % capture->stride == 0) {
                std::ostringstream name;
                name << "frame-" << std::setw(6) << std::setfill('0') << captured++ << ".png";
                if (!capture_frame(engine, renderer, w, h, capture->directory / name.str()))
                    return {frames, std::string("could not write replay capture: ") + SDL_GetError()};
            } else {
                renderer.endFrame();
                if (!visuals.direct_seat) reported_direct_sample.reset();
                else if (replay_done && visuals.direct_confirm_observed_us && reported_direct_sample!=visuals.direct_input_tick) {
                    reported_direct_sample=visuals.direct_input_tick;
                    const auto now=static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
                        std::chrono::steady_clock::now().time_since_epoch()).count());
                    std::cout << "RUNNER_DIRECT_SUBMIT seat=" << visuals.direct_seat << " input_tick=" << visuals.direct_input_tick
                              << " render_tick=" << native_frame->tick << " input_to_confirm_us=" << visuals.direct_input_confirm_us
                              << " input_to_submit_us=" << (now-visuals.direct_confirm_observed_us+visuals.direct_input_confirm_us) << '\n';
                }
                if(sample_fps && show_fps) {
                    const auto submitted=SDL_GetTicksNS();
                    submitted_fps.add(frames+1,static_cast<std::int64_t>(submitted),submitted);
                }
                if (timing) {
                    const auto submitted=SDL_GetTicksNS();
                    engine.flushAndWait();
                    const auto synced=SDL_GetTicksNS();
                    timing->samples.push_back({step,frames+1,visuals.active && native_frame ? native_frame->tick : 0,
                        w,h,visuals.active && native_frame,frame_work_ns+submitted-work_start,synced-submitted,
                        last_submit_ns ? submitted-last_submit_ns : 0});
                    frame_work_ns=0;
                    last_submit_ns=submitted;
                    if ((frames&7u)==7u) timing->observe_gpu(renderer);
                    capture_progress=synced;
                } else if (capture) engine.flushAndWait();
            }
            if (startup) {
                project->restore_direct_startup(visuals.direct_seat);
                const auto& hint=*visuals.direct_startup;
                if (replay_done && reported_startup_sample!=hint.input_tick) {
                    reported_startup_sample=hint.input_tick;
                    const auto submitted=static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
                        std::chrono::steady_clock::now().time_since_epoch()).count());
                    std::cout << "RUNNER_DIRECT_STARTUP_SUBMIT seat=" << hint.local_seat << " input_tick=" << hint.input_tick
                              << " confirmed_tick=" << native_frame->tick << " slot=" << hint.skill_slot
                              << " age=" << hint.sample_tick << " input_to_submit_us="
                              << (submitted-visuals.direct_startup_observed_us+hint.elapsed_us) << '\n';
                }
            }
            if (!visuals.direct_seat) reported_startup_sample.reset();
            awaiting_capture_submission = false;
            ++frames;
            if (project) project->preview_submitted(capture ? step : frames-1,frames);
            if ((smoke && frames == 3) || (replay_done && *replay_done)) {
                if (timing) {
                    timing->observe_gpu(renderer);
                    timing->print_gpu();
                    if (!timing->complete(*frame_timing_path)) return {frames,"could not write frame timing"};
                }
                if (capture && !captured) return {frames, "capture range contains no replay frames"};
                if (wave) {
                    if (!wave->finish(captured*capture->stride*800)) return {frames,"could not finalize replay audio"};
                    std::cout << "RUNNER_CAPTURE_AUDIO_OK samples=" << wave->samples() << " rate=48000 channels=1\n";
                }
                if (capture && presentation && !presentation->ui_images.empty()) {
                    const auto img=render.hud.imageDiagnostics();
                    std::cout << "RUNNER_UI_IMAGE_CACHE bytes=" << img.decoded_bytes
                              << " entries=" << img.cached_entries << " failures=" << img.failed_loads
                              << " surface_bytes=" << render.hud.authoredSurfaceBytes()
                              << " scroll_updates=" << ui_input.scrolls << '\n';
                }
                if (capture) std::cout << "RUNNER_CAPTURE_OK frames=" << captured
                    << " stride=" << capture->stride << " replay_steps=" << replay_steps
                    << " resolution=" << w << 'x' << h << '\n';
                return {frames, {}};
            }
        } else if (timing) {
            ++timing->begin_frame_retries;
            frame_work_ns+=SDL_GetTicksNS()-work_start;
        }
        const auto consumed = SDL_GetTicksNS() - start;
        // A direct session needs wall-clock packet polling even when its local
        // window is being recorded. Ordinary offline captures remain unpaced.
        if ((!replay_done || paced_fps_replay || (capture && visuals.direct_seat)) && consumed < tick_ns)
            SDL_DelayPrecise(tick_ns - consumed);
    }
}

} // namespace desktop

