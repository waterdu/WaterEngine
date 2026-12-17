#pragma once

#include <SDL3/SDL.h>
#include <filament/Engine.h>
#include <filament/Renderer.h>
#include <filament/SwapChain.h>

bool runC02Viewer(SDL_Window* window,
                  filament::Engine& engine,
                  filament::SwapChain* surface,
                  filament::Renderer& renderer,
                  const char* glbPath,
                  const char* frontCapturePath,
                  const char* sideCapturePath,
                  Uint64 startNs,
                  const char* hudScriptPath = nullptr,
                  bool disableHud = false,
                  bool hideShowcaseProps = false);
