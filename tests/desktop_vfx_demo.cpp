#include "filament_kit.hpp"
#include "filament_vfx.hpp"
#include "waterengine/vfx/vfx_runtime.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <backend/PixelBufferDescriptor.h>
#include <filament/Camera.h>
#include <filament/Engine.h>
#include <filament/Renderer.h>
#include <filament/Scene.h>
#include <filament/SwapChain.h>
#include <filament/View.h>
#include <filament/Viewport.h>
#include <math/vec3.h>
#include <utils/EntityManager.h>

#include <array>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    using namespace filament;
    using namespace filament::math;
    namespace vfx = waterengine::vfx;

    const std::string out_png = (argc > 1 && argv[1] && argv[1][0]) ? argv[1] : "";

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::cerr << "desktop_vfx_demo: SDL_Init failed: " << SDL_GetError() << '\n';
        return 1;
    }

    constexpr int kWidth = 320;
    constexpr int kHeight = 240;
    SDL_Window* window = SDL_CreateWindow("WaterEngine VFX Demo", kWidth, kHeight, SDL_WINDOW_HIDDEN);
    if (!window) {
        std::cerr << "desktop_vfx_demo: SDL_CreateWindow failed\n";
        SDL_Quit();
        return 1;
    }

    void* hwnd = SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
    Engine* engine = hwnd ? Engine::create(Engine::Backend::OPENGL) : nullptr;
    if (!engine) {
        std::cerr << "desktop_vfx_demo: Filament Engine::create failed\n";
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    SwapChain* swapChain = engine->createSwapChain(hwnd, SwapChain::CONFIG_READABLE);
    Renderer* renderer = engine->createRenderer();
    Scene* scene = engine->createScene();
    View* view = engine->createView();
    utils::Entity camEntity = utils::EntityManager::get().create();
    Camera* camera = engine->createCamera(camEntity);
    Texture* whiteTex = desktop::createWhiteTexture(*engine);

    view->setScene(scene);
    view->setCamera(camera);
    view->setViewport({0, 0, kWidth, kHeight});
    view->setPostProcessingEnabled(true);
    camera->setProjection(45.0, double(kWidth) / double(kHeight), 0.1, 50.0, Camera::Fov::VERTICAL);
    const float3 eye{0.0f, 2.2f, 5.5f};
    camera->lookAt({eye.x, eye.y, eye.z}, {0.0, 0.8, 0.0}, {0.0, 1.0, 0.0});

    Renderer::ClearOptions clear{};
    clear.clear = true;
    clear.clearColor = {0.02f, 0.02f, 0.04f, 1.0f};
    renderer->setClearOptions(clear);

    const std::string baseDir = SDL_GetBasePath() ? SDL_GetBasePath() : "./";
    desktop::FilamentVfxRenderer vfxRenderer;
    if (!vfxRenderer.init(*engine, *scene, baseDir + "vfx_unlit.filamat", whiteTex)) {
        std::cerr << "desktop_vfx_demo: FilamentVfxRenderer::init failed (baseDir=" << baseDir << ")\n";
        engine->destroy(whiteTex);
        engine->destroyCameraComponent(camEntity);
        utils::EntityManager::get().destroy(camEntity);
        engine->destroy(view);
        engine->destroy(scene);
        engine->destroy(renderer);
        engine->destroy(swapChain);
        Engine::destroy(&engine);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    // Register all four primitive kinds: Billboard, Mesh (Crescent/Ring/Octahedron), Trail, Beam.
    vfx::VfxRuntime runtime;
    runtime.register_clip({
        .clip_id = 1,
        .primitive = vfx::PrimitiveKind::Billboard,
        .blend = vfx::BlendMode::Additive,
        .falloff = vfx::FalloffMode::Radial,
        .duration_ticks = 20,
        .color_start = {1.0f, 0.8f, 0.2f, 1.0f},
        .color_end = {1.0f, 0.2f, 0.1f, 0.0f},
        .emissive_start = {2.5f, 1.5f, 0.4f},
        .scale_start = {0.9f, 0.9f, 0.9f},
        .scale_end = {1.4f, 1.4f, 1.4f},
    });
    runtime.register_clip({
        .clip_id = 2,
        .primitive = vfx::PrimitiveKind::Mesh,
        .shape = vfx::MeshShape::Crescent,
        .blend = vfx::BlendMode::Alpha,
        .falloff = vfx::FalloffMode::RingBand,
        .duration_ticks = 20,
        .color_start = {0.95f, 0.85f, 0.35f, 0.95f},
        .color_end = {0.95f, 0.85f, 0.35f, 0.0f},
        .emissive_start = {2.0f, 1.4f, 0.4f},
        .scale_start = {1.2f, 0.2f, 1.2f},
        .scale_end = {1.4f, 0.2f, 1.4f},
    });
    runtime.register_clip({
        .clip_id = 3,
        .primitive = vfx::PrimitiveKind::Trail,
        .blend = vfx::BlendMode::Additive,
        .falloff = vfx::FalloffMode::Ribbon,
        .duration_ticks = 20,
        .color_start = {0.3f, 0.9f, 1.0f, 0.95f},
        .color_end = {0.3f, 0.9f, 1.0f, 0.0f},
        .emissive_start = {0.8f, 1.8f, 2.4f},
        .scale_start = {1.0f, 0.28f, 0.28f},
        .scale_end = {1.0f, 0.10f, 0.10f},
    });
    runtime.register_clip({
        .clip_id = 4,
        .primitive = vfx::PrimitiveKind::Beam,
        .blend = vfx::BlendMode::Additive,
        .falloff = vfx::FalloffMode::Ribbon,
        .duration_ticks = 20,
        .color_start = {1.0f, 0.4f, 0.9f, 0.95f},
        .color_end = {1.0f, 0.4f, 0.9f, 0.0f},
        .emissive_start = {2.4f, 0.7f, 2.0f},
        .scale_start = {1.0f, 0.25f, 0.25f},
        .scale_end = {1.0f, 0.08f, 0.08f},
    });

    runtime.submit_cue({10, 1, 1, 0}, {.transform = {.position = {-1.2f, 1.0f, 0.0f}}});
    runtime.submit_cue({10, 1, 2, 1}, {.transform = {.position = {0.0f, 0.8f, 0.0f}}});
    runtime.submit_cue({10, 1, 3, 2}, {.transform = {.position = {0.4f, 1.1f, 0.0f}, .direction = {1.0f, 0.0f, 0.0f}, .length = 1.6f}});
    runtime.submit_cue({10, 1, 4, 3}, {.transform = {.position = {-1.6f, 0.4f, 0.2f}, .direction = {1.0f, 0.2f, 0.0f}, .length = 2.8f}});

    auto renderAndMeasure = [&](uint32_t tick, bool savePng) -> uint64_t {
        std::array<vfx::VfxDrawItem, 32> items{};
        const auto ev = runtime.evaluate(tick, items);
        const auto st = vfxRenderer.sync({items.data(), ev.draw_count}, eye);
        if (st.dropped != 0) return 0;

        std::vector<uint8_t> pixels(size_t(kWidth) * kHeight * 4u, 0);
        for (int warm = 0; warm < 2; ++warm) {
            if (renderer->beginFrame(swapChain)) {
                renderer->render(view);
                if (warm == 1) {
                    renderer->readPixels(0, 0, kWidth, kHeight, backend::PixelBufferDescriptor(
                        pixels.data(), pixels.size(), backend::PixelDataFormat::RGBA, backend::PixelDataType::UBYTE));
                }
                renderer->endFrame();
            }
            engine->flushAndWait();
        }

        if (savePng && !out_png.empty()) {
            SDL_Surface* surf = SDL_CreateSurfaceFrom(kWidth, kHeight, SDL_PIXELFORMAT_RGBA32, pixels.data(), kWidth * 4);
            if (surf) {
                SDL_SavePNG(surf, out_png.c_str());
                SDL_DestroySurface(surf);
            }
        }

        uint64_t brightPixels = 0;
        for (size_t i = 0; i < pixels.size(); i += 4) {
            if (pixels[i] > 90 || pixels[i + 1] > 90 || pixels[i + 2] > 90) {
                ++brightPixels;
            }
        }
        return brightPixels;
    };

    const uint64_t litBeforeRollback = renderAndMeasure(12, true);
    runtime.on_rollback(10);
    const uint64_t litAfterRollback = renderAndMeasure(12, false);

    vfxRenderer.shutdown();
    engine->destroy(whiteTex);
    engine->destroyCameraComponent(camEntity);
    utils::EntityManager::get().destroy(camEntity);
    engine->destroy(view);
    engine->destroy(scene);
    engine->destroy(renderer);
    engine->destroy(swapChain);
    engine->flushAndWait();
    Engine::destroy(&engine);
    SDL_DestroyWindow(window);
    SDL_Quit();

    if (litBeforeRollback < 200 || litAfterRollback != 0) {
        std::cerr << "desktop_vfx_demo FAIL: litBefore=" << litBeforeRollback
                  << " litAfterRollback=" << litAfterRollback << '\n';
        return 1;
    }
    std::cout << "DESKTOP_VFX_DEMO PASS lit_before=" << litBeforeRollback
              << " lit_after_rollback=" << litAfterRollback << '\n';
    return 0;
}
