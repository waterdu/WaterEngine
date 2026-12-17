#include "audio_player.hpp"
#include "c02_viewer.hpp"
#include "controls.hpp"
#include "filament_kit.hpp"
#include "hud_overlay.hpp"
#include "waterengine/camera_controller.hpp"
#include "waterengine/guide_config.hpp"
#ifdef WATERENGINE_HAS_SCRIPT
#include "waterengine/lua_host.hpp"
#include <optional>
#endif

#include <filament/Camera.h>
#include <filament/ColorGrading.h>
#include <filament/IndexBuffer.h>
#include <filament/Material.h>
#include <filament/MaterialInstance.h>
#include <filament/RenderableManager.h>
#include <filament/Scene.h>
#include <filament/Texture.h>
#include <filament/TextureSampler.h>
#include <filament/TransformManager.h>
#include <filament/VertexBuffer.h>
#include <filament/View.h>
#include <filament/Viewport.h>
#include <gltfio/AssetLoader.h>
#include <gltfio/FilamentAsset.h>
#include <gltfio/FilamentInstance.h>
#include <gltfio/MaterialProvider.h>
#include <gltfio/ResourceLoader.h>
#include <gltfio/TextureProvider.h>
#include <math/mat4.h>
#include <math/norm.h>
#include <math/vec3.h>
#include <utils/EntityManager.h>
#include <utils/NameComponentManager.h>

#include <windows.h>
#include <psapi.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <vector>

bool saveFrame(filament::Engine&, filament::Renderer&, int, int, const char*);

namespace {
using namespace filament;
using namespace filament::math;

constexpr double kVerticalFov = 38.0;

// Keep the original verification angles. Solve both perspective inequalities
// for each corner, whose eye-space depth is distance - dot(offset, back).
bool fitVerificationCamera(Camera& camera, const Box& bounds, double aspect,
                           double yaw, double pitch, double& distance, bool report) {
    const double3 center(bounds.center);
    const double3 half(bounds.halfExtent);
    const double span = std::max({half.x, half.y, half.z});
    if (!(span > 0) || !std::isfinite(span)) return false;
    const double3 back{std::cos(pitch) * std::sin(yaw), std::sin(pitch),
                       std::cos(pitch) * std::cos(yaw)};
    const double3 right{std::cos(yaw), 0, -std::sin(yaw)};
    const double3 up = cross(back, right);
    constexpr double limit = 0.88; // 6% each side, including 1% extra for rounding.
    const double tanY = std::tan(kVerticalFov * std::acos(-1.0) / 360.0);
    const double tanX = tanY * aspect;
    double3 offsets[8];
    double depthRadius = 0;
    distance = 0;
    for (int i = 0; i < 8; ++i) {
        const double3 p{i & 1 ? half.x : -half.x, i & 2 ? half.y : -half.y,
                        i & 4 ? half.z : -half.z};
        offsets[i] = p;
        const double z = dot(p, back);
        depthRadius = std::max(depthRadius, z);
        distance = std::max({distance, z + std::abs(dot(p, right)) / (limit * tanX),
                                       z + std::abs(dot(p, up)) / (limit * tanY)});
    }
    distance = std::max(distance, depthRadius + span * 0.01);
    // The existing HUD consumes signed 32-bit centimetres.
    if (!std::isfinite(distance) || distance > 21474836.0) return false;
    const double nearPlane = std::min(0.05, (distance - depthRadius) * 0.5);
    const double farPlane = std::max(50.0, (distance + depthRadius) * 1.1);
    camera.setProjection(kVerticalFov, aspect, nearPlane, farPlane, Camera::Fov::VERTICAL);
    camera.lookAt(center + back * distance, center, {0, 1, 0});
    if (report) {
        // Check the actual Filament matrices, including float transform precision.
        const auto vp = camera.getCullingProjectionMatrix() * camera.getViewMatrix();
        double left = 1, rightMargin = 1, top = 1, bottom = 1;
        for (auto p : offsets) {
            const auto clip = vp * double4(center + p, 1.0);
            if (!(clip.w > 0 && std::abs(clip.z) <= clip.w &&
                  std::abs(clip.x) <= 0.9 * clip.w && std::abs(clip.y) <= 0.9 * clip.w)) return false;
            left = std::min(left, 0.5 + 0.5 * clip.x / clip.w);
            rightMargin = std::min(rightMargin, 0.5 - 0.5 * clip.x / clip.w);
            top = std::min(top, 0.5 - 0.5 * clip.y / clip.w);
            bottom = std::min(bottom, 0.5 + 0.5 * clip.y / clip.w);
        }
        std::cout << "C02_FIT distance=" << distance << " near=" << nearPlane << " far=" << farPlane
                  << " margins_lrtb=" << left << ',' << rightMargin << ',' << top << ',' << bottom << '\n';
    }
    return true;
}

using desktop::MeshEntity;
using desktop::SimpleVertex;
using desktop::ToonMaterialProvider;
using desktop::buildFloorMesh;
using desktop::createWhiteTexture;
using desktop::destroyMesh;
using desktop::loadMaterialFile;
using desktop::packNormalAsTangent;
using desktop::shouldSkipOutline;

MeshEntity buildOctahedron(Engine& engine, Scene& scene, MaterialInstance* mi,
                           float3 center, float radius, float heightScale) {
    MeshEntity pm;
    const float3 pTop{0, radius * heightScale, 0};
    const float3 pBot{0, -radius * heightScale, 0};
    const float3 p0{ radius, 0, 0};
    const float3 p1{ 0, 0,  radius};
    const float3 p2{-radius, 0, 0};
    const float3 p3{ 0, 0, -radius};

    const float3 tris[8][3] = {
        {pTop, p1, p0}, {pTop, p2, p1}, {pTop, p3, p2}, {pTop, p0, p3},
        {pBot, p0, p1}, {pBot, p1, p2}, {pBot, p2, p3}, {pBot, p3, p0},
    };
    auto* verts = new SimpleVertex[24];
    auto* idx = new uint16_t[24];
    for (int f = 0; f < 8; ++f) {
        float3 n = normalize(cross(tris[f][1] - tris[f][0], tris[f][2] - tris[f][0]));
        short4 tn = packNormalAsTangent(n);
        for (int k = 0; k < 3; ++k) {
            const int vi = f * 3 + k;
            verts[vi] = {center + tris[f][k], tn, {k == 1 ? 1.0f : 0.0f, k == 2 ? 1.0f : 0.0f}};
            idx[vi] = uint16_t(vi);
        }
    }

    pm.vb = VertexBuffer::Builder()
        .vertexCount(24).bufferCount(1)
        .attribute(VertexAttribute::POSITION, 0, VertexBuffer::AttributeType::FLOAT3,
                   offsetof(SimpleVertex, pos), sizeof(SimpleVertex))
        .attribute(VertexAttribute::TANGENTS, 0, VertexBuffer::AttributeType::SHORT4,
                   offsetof(SimpleVertex, tangent), sizeof(SimpleVertex))
        .normalized(VertexAttribute::TANGENTS)
        .attribute(VertexAttribute::UV0, 0, VertexBuffer::AttributeType::FLOAT2,
                   offsetof(SimpleVertex, uv), sizeof(SimpleVertex))
        .build(engine);
    pm.ib = IndexBuffer::Builder().indexCount(24).bufferType(IndexBuffer::IndexType::USHORT).build(engine);
    pm.vb->setBufferAt(engine, 0, {verts, sizeof(SimpleVertex) * 24,
        [](void* p, size_t, void*) { delete[] static_cast<SimpleVertex*>(p); }});
    pm.ib->setBuffer(engine, {idx, sizeof(uint16_t) * 24,
        [](void* p, size_t, void*) { delete[] static_cast<uint16_t*>(p); }});

    pm.entity = utils::EntityManager::get().create();
    RenderableManager::Builder(1)
        .boundingBox({center, {radius, radius * heightScale, radius}})
        .material(0, mi)
        .geometry(0, RenderableManager::PrimitiveType::TRIANGLES, pm.vb, pm.ib)
        .build(engine, pm.entity);
    scene.addEntity(pm.entity);
    return pm;
}

void printPercentile(const char* label, std::vector<double> samples) {
    std::cout << label << " n=" << samples.size();
    if (!samples.empty()) {
        std::sort(samples.begin(), samples.end());
        auto pct = [&](size_t p) { return samples[(samples.size() * p - 1) / 100]; };
        std::cout << " p50_ms=" << pct(50) << " p95_ms=" << pct(95);
    }
    std::cout << '\n';
}

} // namespace

bool runC02Viewer(SDL_Window* window,
                  Engine& engine,
                  SwapChain* surface,
                  Renderer& renderer,
                  const char* glbPath,
                  const char* frontCapturePath,
                  const char* sideCapturePath,
                  Uint64 startNs,
                  const char* hudScriptPath,
                  bool disableHud,
                  bool hideShowcaseProps) {
    std::cout << "C02_OPTIONS hud=" << (disableHud ? 0 : 1)
              << " showcase_props=" << (hideShowcaseProps ? 0 : 1) << std::endl;
#ifdef WATERENGINE_HAS_SCRIPT
    std::optional<waterengine::script::LuaHost> luaHud;
    if (hudScriptPath) {
        const auto result = luaHud.emplace().load_file(hudScriptPath);
        if (!result.ok) {
            std::cerr << "C02: failed loading Lua HUD " << hudScriptPath << ": " << result.error << '\n';
            return false;
        }
        std::cout << "C03B_HUD_LUA loaded=" << hudScriptPath << " lua=" << luaHud->lua_runtime_version() << std::endl;
    }
#else
    if (hudScriptPath) {
        std::cerr << "C02: --hud-script requires WATERENGINE_SCRIPT=ON\n";
        return false;
    }
#endif

    const std::string base = SDL_GetBasePath();
    Material* toonMat = loadMaterialFile(engine, base + "toon.filamat");
    Material* toonAlphaMat = loadMaterialFile(engine, base + "toon_alpha.filamat");
    Material* outlineMat = loadMaterialFile(engine, base + "outline.filamat");
    Material* floorMat = loadMaterialFile(engine, base + "arena_floor.filamat");
    if (!toonMat || !toonAlphaMat || !outlineMat || !floorMat) {
        std::cerr << "C02: missing compiled .filamat files in " << base << '\n';
        return false;
    }

    Texture* whiteTex = createWhiteTexture(engine);

    // Read GLB file.
    std::ifstream glbFile(glbPath, std::ios::binary | std::ios::ate);
    if (!glbFile) {
        std::cerr << "C02: cannot open GLB " << glbPath << '\n';
        return false;
    }
    const auto glbSize = glbFile.tellg();
    glbFile.seekg(0, std::ios::beg);
    std::vector<uint8_t> glbBytes(static_cast<size_t>(glbSize));
    if (!glbFile.read(reinterpret_cast<char*>(glbBytes.data()), glbSize)) {
        std::cerr << "C02: failed reading GLB " << glbPath << '\n';
        return false;
    }

    const float3 lightDir = normalize(float3{0.48f, 0.72f, 0.55f});
    const float3 shadowTint{0.66f, 0.60f, 0.74f};

    auto* names = new utils::NameComponentManager(utils::EntityManager::get());
    auto* toonProvider = new ToonMaterialProvider(engine, toonMat, toonAlphaMat, whiteTex, lightDir, shadowTint);
    auto* assetLoader = gltfio::AssetLoader::create({&engine, toonProvider, names});

    // Load 2 shared instances: instance[0] = per-material toon/translucent body, instance[1] = backface outline.
    gltfio::FilamentInstance* instances[2] = {nullptr, nullptr};
    gltfio::FilamentAsset* asset = assetLoader->createInstancedAsset(
        glbBytes.data(), uint32_t(glbBytes.size()), instances, 2);
    glbBytes.clear();
    if (!asset || !instances[0] || !instances[1]) {
        std::cerr << "C02: gltfio failed to parse GLB " << glbPath << '\n';
        return false;
    }

    auto* texProvider = gltfio::createStbProvider(&engine);
    gltfio::ResourceLoader resourceLoader({&engine, nullptr, true});
    resourceLoader.addTextureProvider("image/png", texProvider);
    resourceLoader.addTextureProvider("image/jpeg", texProvider);
    if (!resourceLoader.loadResources(asset)) {
        std::cerr << "C02: ResourceLoader::loadResources failed\n";
        return false;
    }
    asset->releaseSourceData();

    // Report skin/joint counts as observed live inside Filament.
    size_t maxJoints = 0;
    const size_t skinCount = instances[0]->getSkinCount();
    for (size_t s = 0; s < skinCount; ++s) {
        const size_t jc = instances[0]->getJointCountAt(s);
        maxJoints = std::max(maxJoints, jc);
    }
    std::cout << "C02_ASSET skins=" << skinCount << " max_joints=" << maxJoints
              << " textures=" << texProvider->getPushedCount()
              << " renderables=" << asset->getRenderableEntityCount() << std::endl;

    TextureSampler linearSampler(TextureSampler::MinFilter::LINEAR_MIPMAP_LINEAR,
                                 TextureSampler::MagFilter::LINEAR,
                                 TextureSampler::WrapMode::REPEAT);

    std::vector<MaterialInstance*> ownedInstances;
    auto makeProceduralToon = [&](Material* baseMat, float4 factor, float3 rim, float3 emissive) {
        MaterialInstance* mi = baseMat->createInstance();
        mi->setParameter("baseColorMap", whiteTex, linearSampler);
        mi->setParameter("baseColorFactor", factor);
        mi->setParameter("baseColorIndex", int32_t(0));
        mi->setParameter("baseColorUvMatrix", mat3f{});
        mi->setParameter("alphaCutoff", 0.5f);
        mi->setParameter("lightDir", lightDir);
        mi->setParameter("shadowTint", shadowTint);
        mi->setParameter("rimColor", rim);
        mi->setParameter("emissiveColor", emissive);
        ownedInstances.push_back(mi);
        return mi;
    };

    MaterialInstance* outlineMi = outlineMat->createInstance();
    outlineMi->setParameter("outlineColor", float4{0.10f, 0.06f, 0.14f, 1.0f});
    constexpr float outlineWidth = 0.0020f;
    outlineMi->setParameter("outlineWidth", outlineWidth);
    ownedInstances.push_back(outlineMi);

    MaterialInstance* floorMi = floorMat->createInstance();
    floorMi->setParameter("baseColor", float3{0.045f, 0.055f, 0.085f});
    floorMi->setParameter("tileColor", float3{0.085f, 0.095f, 0.145f});
    floorMi->setParameter("glowColor", float3{1.15f, 0.32f, 0.58f});
    ownedInstances.push_back(floorMi);

    MaterialInstance* crystalOuterMi = makeProceduralToon(
        toonAlphaMat, {0.42f, 0.88f, 1.0f, 0.44f}, {0.8f, 1.4f, 1.8f}, {0.18f, 0.45f, 0.72f});

    MaterialInstance* crystalCoreMi = makeProceduralToon(
        toonMat, {1.0f, 0.92f, 0.72f, 1.0f}, {0.0f, 0.0f, 0.0f}, {3.6f, 2.4f, 0.95f});

    // Setup Scene, Camera, View with ACES + Bloom + MSAA 4x.
    utils::Entity camEntity = utils::EntityManager::get().create();
    Camera* camera = engine.createCamera(camEntity);
    Scene* scene = engine.createScene();
    View* view = engine.createView();
    view->setScene(scene);
    view->setCamera(camera);
    view->setPostProcessingEnabled(true);
    view->setMultiSampleAntiAliasingOptions({.enabled = true, .sampleCount = 4});

    View::BloomOptions bloom{};
    bloom.strength = 0.32f;
    bloom.threshold = true;
    bloom.enabled = true;
    view->setBloomOptions(bloom);

    ColorGrading* grading = ColorGrading::Builder()
        .toneMapping(ColorGrading::ToneMapping::ACES)
        .build(engine);
    view->setColorGrading(grading);

    Renderer::ClearOptions clear;
    clear.clear = true;
    clear.clearColor = {0.032f, 0.036f, 0.068f, 1.0f};
    renderer.setClearOptions(clear);

    // Center character feet on y=0.
    const Aabb box = asset->getBoundingBox();
    const float3 center = box.center();
    const float3 extent = box.extent();
    const float charHeight = std::max(0.5f, extent.y * 2.0f);
    const mat4f placeMat = mat4f::translation(float3{-center.x, -box.min.y, -center.z});
    auto& tm = engine.getTransformManager();
    auto& rm = engine.getRenderableManager();

    const bool verifyMode = (frontCapturePath != nullptr && sideCapturePath != nullptr);
    Box worldBounds{};
    bool haveBounds = false;
    for (int idx = 0; idx < 2; ++idx) {
        auto rootInst = tm.getInstance(instances[idx]->getRoot());
        if (rootInst) tm.setTransform(rootInst, placeMat);

        const utils::Entity* ents = instances[idx]->getEntities();
        const size_t count = instances[idx]->getEntityCount();
        for (size_t i = 0; i < count; ++i) {
            auto rInst = rm.getInstance(ents[i]);
            if (!rInst) continue;
            const char* rawName = asset->getName(ents[i]);
            const std::string name = rawName ? rawName : "";

            if (idx == 0) {
                if (verifyMode) {
                    const auto world = tm.getWorldTransform(tm.getInstance(ents[i]));
                    Box part = rigidTransform(rm.getAxisAlignedBoundingBox(rInst), world);
                    // The outline vertex shader displaces vertices in world units.
                    if (!part.isEmpty() && !shouldSkipOutline(name)) {
                        part.halfExtent += float3{outlineWidth, outlineWidth, outlineWidth};
                    }
                    if (haveBounds) worldBounds.unionSelf(part);
                    else worldBounds = part;
                    haveBounds = true;
                }
                // Instance 0 keeps per-material ToonMaterialProvider instances bound by gltfio.
                scene->addEntity(ents[i]);
            } else {
                // Instance 1: backface outline only on solid body/outfit/hair parts (skip facial decals & translucent).
                if (!shouldSkipOutline(name)) {
                    const size_t primCount = rm.getPrimitiveCount(rInst);
                    for (size_t p = 0; p < primCount; ++p) {
                        rm.setMaterialInstanceAt(rInst, p, outlineMi);
                    }
                    scene->addEntity(ents[i]);
                }
            }
        }
    }

    // Add procedural 3D sanctuary floor & optional translucent blooming crystal showcase.
    MeshEntity floorMesh = buildFloorMesh(engine, *scene, floorMi, 8.0f);
    MeshEntity crystalOuter{};
    MeshEntity crystalCore{};
    if (!hideShowcaseProps) {
        crystalOuter = buildOctahedron(engine, *scene, crystalOuterMi,
                                       {0.68f, charHeight * 0.62f, 0.12f}, 0.24f, 1.45f);
        crystalCore = buildOctahedron(engine, *scene, crystalCoreMi,
                                      {0.68f, charHeight * 0.62f, 0.12f}, 0.10f, 1.45f);
    }

    waterengine::input::CameraController camCtrl;
    desktop::AudioPlayer audioPlayer;
    audioPlayer.init(false);
    desktop::HudOverlay hudOverlay;
    if (!disableHud) {
        const bool hudReady = hudOverlay.init(engine, base + "hud_overlay.filamat");
        if (!hudReady) {
            std::cerr << "C03b: HudOverlay init failed\n";
            return false;
        }
    }

    bool quit = false, minimized = false, focused = true;
    bool strafeLeft = false, strafeRight = false;
    bool simulateLowHp = false;

    Uint64 previous = SDL_GetTicksNS(), sampleStart = 0;
    int64_t gpuStart = 0;
    unsigned frames = 0;
    std::vector<double> cpuSamples;
    std::map<uint32_t, double> gpuSamples;
    bool capturedFront = false, capturedSide = false, ok = true;

    while (!quit) {
        const auto frameStart = SDL_GetTicksNS();
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            switch (e.type) {
            case SDL_EVENT_QUIT:
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                quit = true;
                break;
            case SDL_EVENT_WINDOW_FOCUS_LOST:
                focused = false;
                strafeLeft = strafeRight = false;
                camCtrl.on_focus_lost();
                audioPlayer.set_suspended(true);
                break;
            case SDL_EVENT_WINDOW_FOCUS_GAINED:
                focused = true;
                if (!minimized) audioPlayer.set_suspended(false);
                break;
            case SDL_EVENT_WINDOW_MINIMIZED:
                minimized = true;
                strafeLeft = strafeRight = false;
                camCtrl.on_focus_lost();
                audioPlayer.set_suspended(true);
                break;
            case SDL_EVENT_WINDOW_RESTORED:
                minimized = false;
                if (focused) audioPlayer.set_suspended(false);
                break;
            case SDL_EVENT_KEY_DOWN:
            case SDL_EVENT_KEY_UP: {
                if (!focused || minimized || e.key.repeat) break;
                const bool down = (e.type == SDL_EVENT_KEY_DOWN);
                switch (e.key.key) {
                case SDLK_ESCAPE: if (down) quit = true; break;
                case SDLK_R:      if (down) camCtrl.reset(); break;
                case SDLK_TAB:
                case SDLK_L:
                    if (down) {
                        camCtrl.toggle_lock();
                        audioPlayer.trigger({frames, 1u, waterengine::audio::AudioCueId::LockToggle});
                    }
                    break;
                case SDLK_H:
                    if (down) {
                        simulateLowHp = !simulateLowHp;
                        if (simulateLowHp) {
                            audioPlayer.trigger({frames, 1u, waterengine::audio::AudioCueId::LowHpAlert});
                        }
                    }
                    break;
                case SDLK_J:
                    if (down) audioPlayer.trigger({frames, 1u, waterengine::audio::AudioCueId::CastSlash});
                    break;
                case SDLK_K:
                    if (down) audioPlayer.trigger({frames, 1u, waterengine::audio::AudioCueId::CastWheel});
                    break;
                case SDLK_A:      strafeLeft = down; camCtrl.set_strafe(strafeLeft, strafeRight); break;
                case SDLK_D:      strafeRight = down; camCtrl.set_strafe(strafeLeft, strafeRight); break;
                }
                break;
            }
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
            case SDL_EVENT_MOUSE_BUTTON_UP:
                if (!focused || minimized) break;
                camCtrl.on_mouse_button(e.button.button == SDL_BUTTON_RIGHT,
                                        e.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
                break;
            case SDL_EVENT_MOUSE_MOTION:
                if (!focused || minimized) break;
                camCtrl.on_mouse_move(e.motion.xrel, e.motion.yrel);
                break;
            case SDL_EVENT_MOUSE_WHEEL:
                if (!focused || minimized) break;
                camCtrl.on_mouse_wheel(e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED
                                           ? -e.wheel.y : e.wheel.y);
                break;
            default:
                break;
            }
        }
        if (quit) break;

        int width = 0, height = 0;
        if (!SDL_GetWindowSizeInPixels(window, &width, &height)) { ok = false; break; }
        if (minimized || width <= 0 || height <= 0) {
            if (SDL_WaitEventTimeout(&e, 100)) {
                if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) quit = true;
                else if (e.type == SDL_EVENT_WINDOW_RESTORED) minimized = false;
            }
            previous = SDL_GetTicksNS();
            continue;
        }

        const float dtSec = float(frameStart - previous) * 1e-9f;
        previous = frameStart;

        double camYaw = camCtrl.yaw();
        double camPitch = camCtrl.pitch();
        double camDist = camCtrl.distance_meters();

        if (!verifyMode) {
            // Lock-on target is the floating crystal at (0.68, *, 0.12).
            camCtrl.update(dtSec, 0.0f, 0.0f, 0.68f, 0.12f);
            camYaw = camCtrl.yaw();
            camPitch = camCtrl.pitch();
            camDist = camCtrl.distance_meters();
        } else if (!capturedFront) {
            camYaw = 0.0;
            camPitch = 0.12;
        } else if (!capturedSide) {
            camYaw = 0.62;
            camPitch = 0.18;
        } else {
            camYaw = 0.25 * std::sin(float(frames) * 0.02f);
            camPitch = 0.14;
        }

        const double aspect = double(width) / double(height);
        view->setViewport({0, 0, uint32_t(width), uint32_t(height)});
        if (verifyMode) {
            if (!fitVerificationCamera(*camera, worldBounds, aspect, camYaw, camPitch, camDist,
                                       frames == 8 || frames == 14)) {
                std::cerr << "C02: invalid bounds or verification projection\n";
                ok = false;
                break;
            }
        } else {
            camera->setProjection(kVerticalFov, aspect, 0.05, 50.0, Camera::Fov::VERTICAL);
            const double targetY = charHeight * 0.52;
            const double cosP = std::cos(camPitch);
            const double3 eye{
                camDist * cosP * std::sin(camYaw),
                targetY + camDist * std::sin(camPitch),
                camDist * cosP * std::cos(camYaw)
            };
            camera->lookAt(eye, {0.0, targetY, 0.0}, {0.0, 1.0, 0.0});
        }

        // Build read-only SimSummary & CameraHudInput for Lua HUD orchestration.
        desktop::HudOverlayState hudState{};
#ifdef WATERENGINE_HAS_SCRIPT
        if (luaHud) {
            waterengine::config::SimSummary hudSummary{};
            hudSummary.rules_version = 1;
            hudSummary.tick = frames;
            hudSummary.p1_max_hp = 1000;
            const bool showLowHp = verifyMode ? capturedFront : simulateLowHp;
            hudSummary.p1_hp = showLowHp ? 240 : 1000;
            hudSummary.p2_max_hp = 1000;
            hudSummary.p2_hp = 820;
            hudSummary.p1_mana = showLowHp ? 320 : 680;
            const bool hudLocked = verifyMode ? capturedFront : camCtrl.locked();
            const int32_t hudDistCm = int32_t(std::lround(camDist * 100.0));
            const bool hudGrace = verifyMode ? false : (camCtrl.grace_remaining() > 0.0f);

            const auto hudCall = luaHud->eval_hud(hudSummary, hudLocked, hudDistCm, hudGrace);
            if (!hudCall.ok) {
                std::cerr << "C02: on_hud_update failed in " << hudScriptPath << ": " << hudCall.error << '\n';
                ok = false;
                break;
            }
            const auto& src = luaHud->hud_state();
            hudState.title = src.title;
            hudState.hp_text = src.hp_text;
            hudState.hp_ratio = src.hp_ratio;
            hudState.mana_text = src.mana_text;
            hudState.mana_ratio = src.mana_ratio;
            hudState.lock_badge = src.lock_badge;
            hudState.alert_text = src.alert_text;
            hudState.disabled_text = src.disabled_text;
            hudState.alert_active = src.alert_active;
            hudState.valid = src.valid;
        }
#endif
        if (!disableHud) {
            hudOverlay.update(engine, width, height, hudState);
        }
        if (verifyMode && frames == 10) {
            audioPlayer.trigger({10u, 1u, waterengine::audio::AudioCueId::CastSlash}, 0.20f);
        } else if (verifyMode && frames == 11) {
            // Simulate rollback to tick 10 and re-emitting the same event: must deduplicate.
            audioPlayer.on_rollback(10u);
            audioPlayer.trigger({10u, 1u, waterengine::audio::AudioCueId::CastSlash}, 0.20f);
        }
        audioPlayer.pump();
        audioPlayer.on_confirmed_tick(frames);

        if (!renderer.beginFrame(surface)) {
            SDL_Delay(1);
            continue;
        }
        renderer.setClearOptions(clear);
        renderer.render(view);
        if (!disableHud) {
            hudOverlay.render(renderer);
        }

        if (verifyMode && !capturedFront && frames == 8) {
            if (!saveFrame(engine, renderer, width, height, frontCapturePath)) { ok = false; break; }
            capturedFront = true;
            std::cout << "C02_CAPTURE front=" << frontCapturePath << " size=" << width << 'x' << height << std::endl;
        } else if (verifyMode && capturedFront && !capturedSide && frames == 14) {
            if (!saveFrame(engine, renderer, width, height, sideCapturePath)) { ok = false; break; }
            capturedSide = true;
            std::cout << "C02_CAPTURE side=" << sideCapturePath << " size=" << width << 'x' << height << std::endl;
        } else {
            renderer.endFrame();
        }

        const auto submitted = SDL_GetTicksNS();
        ++frames;
        if (frames == 1) {
            std::cout << "C02_READY " << width << 'x' << height
                      << " first_submit_ms=" << (submitted - startNs) / 1e6 << std::endl;
        }

        if (verifyMode && frames == 60) {
            sampleStart = submitted;
            gpuStart = std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count();
        }
        if (verifyMode && frames > 60) {
            cpuSamples.push_back((submitted - frameStart) / 1e6);
            for (const auto& info : renderer.getFrameInfoHistory(renderer.getMaxFrameHistorySize())) {
                if (info.beginFrame >= gpuStart && info.gpuFrameDuration > 0) {
                    gpuSamples[info.frameId] = info.gpuFrameDuration / 1e6;
                }
            }
            if (frames == 360) {
                PROCESS_MEMORY_COUNTERS pmc{};
                GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc));
                std::cout << "C02_BENCH sample_ms=" << (submitted - sampleStart) / 1e6
                          << " peak_working_set_bytes=" << pmc.PeakWorkingSetSize << '\n';
                printPercentile("C02_CPU_SUBMIT", cpuSamples);
                std::vector<double> gtimes;
                for (auto [id, ms] : gpuSamples) gtimes.push_back(ms);
                printPercentile("C02_GPU", gtimes);
                break;
            }
        }

        constexpr Uint64 frameBudget = 1'000'000'000 / 60;
        const auto elapsed = SDL_GetTicksNS() - frameStart;
        if (elapsed < frameBudget) SDL_DelayPrecise(frameBudget - elapsed);
    }

    // Clean teardown in reverse dependency order.
    if (verifyMode) {
        std::cout << "C03C_AUDIO_STATS device=" << (audioPlayer.device_ready() ? "ready" : "fallback")
                  << " played=" << audioPlayer.scheduler().played_count()
                  << " deduped=" << audioPlayer.scheduler().deduped_count() << std::endl;
    }
    audioPlayer.shutdown();
    engine.flushAndWait();
    if (!disableHud) {
        hudOverlay.shutdown(engine);
    }
    destroyMesh(engine, *scene, crystalCore);
    destroyMesh(engine, *scene, crystalOuter);
    destroyMesh(engine, *scene, floorMesh);

    scene->removeEntities(asset->getEntities(), asset->getEntityCount());
    assetLoader->destroyAsset(asset);
    gltfio::AssetLoader::destroy(&assetLoader);
    toonProvider->destroyMaterials();
    delete toonProvider;
    delete texProvider;
    delete names;

    for (auto* mi : ownedInstances) engine.destroy(mi);
    engine.destroy(whiteTex);
    engine.destroy(floorMat);
    engine.destroy(outlineMat);
    engine.destroy(toonAlphaMat);
    engine.destroy(toonMat);
    engine.destroy(grading);
    engine.destroy(view);
    engine.destroy(scene);
    engine.destroyCameraComponent(camEntity);
    utils::EntityManager::get().destroy(camEntity);

    return ok && (!verifyMode || (capturedFront && capturedSide));
}
