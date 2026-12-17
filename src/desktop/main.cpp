#include "c02_viewer.hpp"
#include "controls.hpp"
#include "scene.hpp"
#include "waterengine/version.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <backend/PixelBufferDescriptor.h>
#include <filament/Renderer.h>
#include <filament/SwapChain.h>
#include <windows.h>
#include <shellapi.h>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace filament;

// Only screenshot outputs go to SDL. GLB and Lua readers still use CRT argv.
bool capturePaths(int argc, int first, std::string& front, std::string* side) {
    int count = 0;
    auto args = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!args) return false;
    auto convert = [&](int index, std::string& path) {
        // Check both destinations before C02 can overwrite a previous front view.
        const std::filesystem::path target(args[index]);
        if (!target.has_filename()) return false;
        const auto attributes = GetFileAttributesW(target.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES) {
            if (GetLastError() != ERROR_FILE_NOT_FOUND) return false;
        } else if (attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_READONLY)) {
            return false;
        }
        std::unique_ptr<char, decltype(&SDL_free)> utf8(SDL_iconv_wchar_utf8(args[index]), SDL_free);
        if (!utf8 || !*utf8) return false;
        path = utf8.get();
        return true;
    };
    const bool ok = count == argc && convert(first, front) &&
                    (!side || convert(first + 1, *side));
    LocalFree(args);
    return ok;
}

// Publish only a complete PNG. A write or close failure must not truncate a
// previous capture. Keep the temporary file on the destination volume.
bool savePNG(SDL_Surface* surface, const char* path) {
    const auto target = std::filesystem::u8path(path);
    const auto parent = target.has_parent_path() ? target.parent_path() : std::filesystem::path(L".");
    wchar_t temp[MAX_PATH];
    if (!GetTempFileNameW(parent.c_str(), L"wex", 0, temp))
        return SDL_SetError("Cannot create screenshot temporary file (Win32 %lu)", GetLastError());
    std::unique_ptr<char, decltype(&SDL_free)> name(SDL_iconv_wchar_utf8(temp), SDL_free);
    SDL_IOStream* output = name ? SDL_IOFromFile(name.get(), "wb") : nullptr;
    bool ok = output && SDL_SavePNG_IO(surface, output, false);
    if (output && !SDL_CloseIO(output)) ok = false;
    if (ok && SDL_RenamePath(name.get(), path)) return true;
    DeleteFileW(temp);
    return false;
}

void report(const char* label, std::vector<double> samples) {
    std::cout << label << " n=" << samples.size();
    if (!samples.empty()) {
        std::sort(samples.begin(), samples.end());
        auto percentile = [&](size_t p) { return samples[(samples.size() * p - 1) / 100]; };
        std::cout << " p50_ms=" << percentile(50) << " p95_ms=" << percentile(95);
    }
    std::cout << '\n';
}

} // namespace


bool saveFrame(filament::Engine& engine, filament::Renderer& renderer, int width, int height, const char* path) {
    using namespace filament;
    std::vector<uint8_t> pixels(size_t(width) * height * 4);
    renderer.readPixels(0, 0, width, height, backend::PixelBufferDescriptor(
            pixels.data(), pixels.size(), backend::PixelDataFormat::RGBA,
            backend::PixelDataType::UBYTE));
    renderer.endFrame();
    engine.flushAndWait();
    SDL_Surface* surface = SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_RGBA32,
            pixels.data(), width * 4);
    if (!surface) return false;
    const bool ok = savePNG(surface, path);
    if (!ok) std::cerr << "Cannot save PNG " << path << ": " << SDL_GetError() << '\n';
    SDL_DestroySurface(surface);
    return ok;
}

namespace {
bool run(SDL_Window* window, Engine& engine, SwapChain* surface, Renderer& renderer,
         bool empty, const char* capture, Uint64 start) {
    sample::Scene scene(engine);
    if (!empty) {
        const auto path = std::string(SDL_GetBasePath()) + "island.filamat";
        size_t size = 0;
        auto data = static_cast<char*>(SDL_LoadFile(path.c_str(), &size));
        const bool ok = data && scene.addIsland({data, size});
        SDL_free(data);
        if (!ok) {
            std::cerr << "Cannot load " << path << '\n';
            return false;
        }
    }
    Renderer::ClearOptions clear;
    clear.clearColor = {0.055f, 0.105f, 0.18f, 1.0f};
    clear.clear = true;
    renderer.setClearOptions(clear);

    desktop::Controls controls;
    Uint64 previous = SDL_GetTicksNS(), sampleStart = 0;
    int64_t gpuStart = 0;
    unsigned frames = 0;
    std::vector<double> cpu;
    std::map<uint32_t, double> gpu;
    while (!controls.quit) {
        const auto frameStart = SDL_GetTicksNS();
        SDL_Event event;
        while (SDL_PollEvent(&event)) controls.handle(event);
        if (controls.quit) break;
        int width, height;
        if (!SDL_GetWindowSizeInPixels(window, &width, &height)) return false;
        if (controls.minimized || width <= 0 || height <= 0) {
            if (SDL_WaitEventTimeout(&event, 100)) controls.handle(event);
            previous = SDL_GetTicksNS();
            continue;
        }
        controls.update(float(frameStart - previous) * 1e-9f);
        previous = frameStart;
        const auto& orbit = controls.orbit;
        scene.setCamera(width, height, orbit.yaw, orbit.pitch, orbit.zoom);
        if (!renderer.beginFrame(surface)) {
            SDL_Delay(1);
            continue;
        }
        renderer.render(scene.view());
        if (capture && frames == 7) return saveFrame(engine, renderer, width, height, capture);
        renderer.endFrame();
        const auto submitted = SDL_GetTicksNS();
        ++frames;
        if (frames == 1) {
            std::cout << width << 'x' << height << " first_submit_ms="
                      << (submitted - start) / 1e6 << std::endl;
        }
        if (empty && frames == 60) {
            sampleStart = submitted;
            // FrameInfo uses steady_clock. Skipped beginFrame calls also advance frame IDs.
            gpuStart = std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now().time_since_epoch()).count();
        }
        if (empty && frames > 60) {
            cpu.push_back((submitted - frameStart) / 1e6);
            for (const auto& info : renderer.getFrameInfoHistory(renderer.getMaxFrameHistorySize())) {
                if (info.beginFrame >= gpuStart && info.gpuFrameDuration > 0)
                    gpu[info.frameId] = info.gpuFrameDuration / 1e6;
            }
            if (frames == 360) {
                std::cout << "sample_ms=" << (submitted - sampleStart) / 1e6 << '\n';
                report("cpu_submit", cpu);
                std::vector<double> times;
                for (auto [id, ms] : gpu) times.push_back(ms);
                report("gpu", times);
                return true;
            }
        }
        constexpr Uint64 frameBudget = 1'000'000'000 / 60;
        const auto elapsed = SDL_GetTicksNS() - frameStart;
        if (elapsed < frameBudget) SDL_DelayPrecise(frameBudget - elapsed);
    }
    return !empty && !capture;
}
} // namespace

int main(int argc, char** argv) {
    SDL_SetMainReady();
    const auto start = SDL_GetTicksNS();
    const std::string_view command = argc > 1 ? argv[1] : "";
    const char* hudScriptPath = nullptr;
    bool disableHud = false;
    bool hideShowcaseProps = false;
    const int c02Args = command == "--c02" ? 3 : command == "--c02-verify" ? 5 : 0;
    bool c02OptsOk = c02Args > 0 && argc >= c02Args;
    for (int i = c02Args; c02OptsOk && i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--hud-script") {
            if (hudScriptPath || i + 1 >= argc) { c02OptsOk = false; break; }
            hudScriptPath = argv[++i];
        } else if (arg == "--no-hud") {
            disableHud = true;
        } else if (arg == "--clean") {
            disableHud = true;
            hideShowcaseProps = true;
        } else {
            c02OptsOk = false;
        }
    }
    if (hudScriptPath && disableHud) {
        std::cerr << "Cannot combine --hud-script with --no-hud or --clean.\n";
        return 2;
    }
    const bool c02Preview = c02Args == 3 && c02OptsOk;
    const bool c02Verify = c02Args == 5 && c02OptsOk;
    const bool empty = argc == 2 && std::string_view(argv[1]) == "--empty";
    const bool capture = argc == 3 && command == "--capture";
    std::string frontPath, sidePath;
    if ((capture || c02Verify) &&
            !capturePaths(argc, capture ? 2 : 3, frontPath, c02Verify ? &sidePath : nullptr)) {
        std::cerr << "Invalid screenshot path.\n";
        return 2;
    }
    if (argc > 1 && !empty && !capture && !c02Preview && !c02Verify) {
        std::cerr << "Usage: waterengine_desktop [--empty | --capture file.png"
                     " | --c02 model.glb | --c02-verify model.glb front.png side.png]\n";
        std::cerr << "C02 options: [--no-hud | --clean]"
#ifdef WATERENGINE_HAS_SCRIPT
                     " | [--hud-script file.lua]"
#endif
                     "\n";
        return 2;
    }

    const bool wide = c02Preview || c02Verify;
    const auto title = std::string("WaterEngine ") + std::string(waterengine::version())
            + (c02Verify ? "  |  C02 Verify" : c02Preview ? "  |  C02 Toon 3D" : empty ? "  |  Empty" : "  |  Beacon Island");
    std::cout << title << std::endl;
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::cerr << SDL_GetError() << '\n';
        return 1;
    }
    SDL_Window* window = SDL_CreateWindow(title.c_str(), wide ? 1280 : 960, wide ? 720 : 640,
            SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    void* hwnd = window ? SDL_GetPointerProperty(SDL_GetWindowProperties(window),
            SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr) : nullptr;
    auto* engine = hwnd ? Engine::create(Engine::Backend::OPENGL) : nullptr;
    bool ok = false;
    if (engine) {
        auto* surface = engine->createSwapChain(hwnd, (capture || c02Verify) ? SwapChain::CONFIG_READABLE : 0);
        auto* renderer = engine->createRenderer();
        ok = c02Verify ? runC02Viewer(window, *engine, surface, *renderer, argv[2], frontPath.c_str(), sidePath.c_str(), start, hudScriptPath, disableHud, hideShowcaseProps)
                : c02Preview ? runC02Viewer(window, *engine, surface, *renderer, argv[2], nullptr, nullptr, start, hudScriptPath, disableHud, hideShowcaseProps)
                : run(window, *engine, surface, *renderer, empty, capture ? frontPath.c_str() : nullptr, start);
        engine->destroy(renderer);
        engine->destroy(surface);
        engine->flushAndWait();
        Engine::destroy(&engine);
    }
    if (!ok) std::cerr << "Desktop sample failed or interrupted. SDL: " << SDL_GetError() << '\n';
    if (window) SDL_DestroyWindow(window);
    SDL_Quit();
    return ok ? 0 : 1;
}
