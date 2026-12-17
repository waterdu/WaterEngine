#pragma once

#include <filament/Engine.h>
#include <utils/Entity.h>
#include <span>
#include <vector>

namespace sample {

// The host owns the engine, native window, swap chain and frame loop.
class Scene {
public:
    explicit Scene(filament::Engine& engine);
    ~Scene();
    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;

    bool addIsland(std::span<const char> package);
    bool addBoard(std::span<const char> package);
    void upload(std::vector<uint32_t> pixels);
    void setCamera(unsigned width, unsigned height, float yaw, float pitch, float zoom);
    filament::View* view() const { return view_; }

private:
    bool load(std::span<const char> package, bool board);
    filament::Texture* texture_ = nullptr;
    filament::Engine& engine_;
    utils::Entity cameraEntity_, model_;
    filament::Camera* camera_;
    filament::Scene* scene_;
    filament::View* view_;
    filament::Material* material_ = nullptr;
    filament::VertexBuffer* vertices_ = nullptr;
    filament::IndexBuffer* indices_ = nullptr;
};

} // namespace sample
