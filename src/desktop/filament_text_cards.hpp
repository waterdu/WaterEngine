#pragma once

#include "waterengine/lua_host.hpp"

#include <filament/Engine.h>
#include <filament/IndexBuffer.h>
#include <filament/Material.h>
#include <filament/MaterialInstance.h>
#include <filament/Scene.h>
#include <filament/VertexBuffer.h>
#include <utils/Entity.h>

#include <array>
#include <cstdint>
#include <map>
#include <vector>

namespace filament {
class Texture;
}

namespace desktop {

// World-space runtime text cards. Each TextCardCue binds a LuaHost
// text_texture handle (CPU RGBA rows, top row first) to one unlit quad.
// Textures are uploaded through Filament Texture::setImage and re-uploaded
// in place when the LuaHost slot version changes.
class FilamentTextCards {
public:
    ~FilamentTextCards() { shutdown(); }

    bool init(filament::Engine& engine, filament::Scene& scene, const std::string& materialPath);
    void shutdown();
    // Drops every card and GPU texture but keeps the material and shared quad.
    void reset();
    void sync(const std::vector<waterengine::script::TextCardCue>& cues,
              const std::map<uint32_t, waterengine::script::TextTextureSlot>& textures,
              bool visible);
    void updateCamera(float x, float y, float z);

    bool initialized() const noexcept { return initialized_; }
    size_t activeCount() const noexcept { return active_; }
    size_t textureCount() const noexcept { return textures_.size(); }
    uint64_t uploadCount() const noexcept { return uploads_; }
    uint64_t updateCount() const noexcept { return updates_; }

private:
    struct GpuTexture {
        filament::Texture* texture = nullptr;
        int width = 0, height = 0;
        uint32_t version = 0;
    };
    struct Card {
        utils::Entity entity{};
        filament::MaterialInstance* mi = nullptr;
        uint32_t texture_handle = 0;
        float x = 0.f, y = 0.f, z = 0.f;
        float width_cm = 100.f, height_cm = 50.f;
        float yaw_deg = 0.f, pitch_deg = 0.f, roll_deg = 0.f;
        bool billboard = false;
        bool shown = false;
    };

    static bool slotValid(const waterengine::script::TextTextureSlot& slot);
    void upload(filament::Texture& texture, const waterengine::script::TextTextureSlot& slot);
    bool ensureTexture(uint32_t handle, const waterengine::script::TextTextureSlot& slot);
    Card createCard(uint32_t id);
    void destroyCard(Card& card);
    void removeCard(uint32_t id);
    void removeCardsForTexture(uint32_t handle);
    void applyCard(Card& card, const waterengine::script::TextCardCue& cue,
                   const GpuTexture& texture);
    void applyTransform(const Card& card);

    filament::Engine* engine_ = nullptr;
    filament::Scene* scene_ = nullptr;
    filament::Material* material_ = nullptr;
    filament::VertexBuffer* vb_ = nullptr;
    filament::IndexBuffer* ib_ = nullptr;
    bool initialized_ = false;
    std::map<uint32_t, Card> cards_;
    std::map<uint32_t, GpuTexture> textures_;
    std::array<float, 3> camera_eye_{{0.f, 0.f, 5.f}};
    size_t active_ = 0;
    uint64_t uploads_ = 0, updates_ = 0;
};

} // namespace desktop