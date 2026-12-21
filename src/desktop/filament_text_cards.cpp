#include "filament_text_cards.hpp"
#include "filament_kit.hpp"

#include <filament/RenderableManager.h>
#include <filament/Texture.h>
#include <filament/TextureSampler.h>
#include <filament/TransformManager.h>
#include <math/mat4.h>
#include <math/vec3.h>
#include <math/vec4.h>
#include <utils/EntityManager.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>

namespace desktop {
using namespace filament;
using namespace filament::math;
namespace {

struct TextCardVertex {
    float3 pos;
    float2 uv;
};

constexpr uint32_t max_cards = 64;
constexpr int max_texture_dimension = 2048;
constexpr float deg_to_rad = 0.017453292519943295f;

} // namespace

bool FilamentTextCards::slotValid(const waterengine::script::TextTextureSlot& slot) {
    return slot.width > 0 && slot.height > 0 &&
        slot.width <= max_texture_dimension && slot.height <= max_texture_dimension &&
        slot.rgba.size() >= size_t(slot.width) * size_t(slot.height) * 4u;
}

bool FilamentTextCards::init(Engine& engine, Scene& scene, const std::string& materialPath) {
    shutdown();
    engine_ = &engine;
    scene_ = &scene;
    material_ = loadMaterialFile(engine, materialPath);
    if (!material_) {
        engine_ = nullptr;
        scene_ = nullptr;
        return false;
    }
    // Top edge (y=+0.5) maps to uv.y=0 so CPU RGBA rows stay upright.
    auto* verts = new TextCardVertex[4]{
        {{-0.5f,  0.5f, 0.0f}, {0.0f, 0.0f}},
        {{ 0.5f,  0.5f, 0.0f}, {1.0f, 0.0f}},
        {{ 0.5f, -0.5f, 0.0f}, {1.0f, 1.0f}},
        {{-0.5f, -0.5f, 0.0f}, {0.0f, 1.0f}},
    };
    auto* idx = new uint16_t[6]{0, 3, 1, 1, 3, 2};
    vb_ = VertexBuffer::Builder()
        .vertexCount(4).bufferCount(1)
        .attribute(VertexAttribute::POSITION, 0, VertexBuffer::AttributeType::FLOAT3,
                   offsetof(TextCardVertex, pos), sizeof(TextCardVertex))
        .attribute(VertexAttribute::UV0, 0, VertexBuffer::AttributeType::FLOAT2,
                   offsetof(TextCardVertex, uv), sizeof(TextCardVertex))
        .build(engine);
    ib_ = IndexBuffer::Builder().indexCount(6).bufferType(IndexBuffer::IndexType::USHORT).build(engine);
    if (!vb_ || !ib_) {
        shutdown();
        return false;
    }
    vb_->setBufferAt(engine, 0, {verts, sizeof(TextCardVertex) * 4,
        [](void* p, size_t, void*) { delete[] static_cast<TextCardVertex*>(p); }});
    ib_->setBuffer(engine, {idx, sizeof(uint16_t) * 6,
        [](void* p, size_t, void*) { delete[] static_cast<uint16_t*>(p); }});
    initialized_ = true;
    return true;
}

void FilamentTextCards::shutdown() {
    if (!engine_) {
        initialized_ = false;
        return;
    }
    reset();
    if (vb_) { engine_->destroy(vb_); vb_ = nullptr; }
    if (ib_) { engine_->destroy(ib_); ib_ = nullptr; }
    if (material_) { engine_->destroy(material_); material_ = nullptr; }
    engine_ = nullptr;
    scene_ = nullptr;
    initialized_ = false;
    uploads_ = updates_ = 0;
}

void FilamentTextCards::reset() {
    if (!engine_) return;
    for (auto& [id, card] : cards_) destroyCard(card);
    cards_.clear();
    for (auto& [handle, texture] : textures_) {
        if (texture.texture) engine_->destroy(texture.texture);
    }
    textures_.clear();
    active_ = 0;
}

void FilamentTextCards::destroyCard(Card& card) {
    if (!engine_) return;
    if (card.entity) {
        if (card.shown && scene_) scene_->remove(card.entity);
        engine_->destroy(card.entity);
        utils::EntityManager::get().destroy(card.entity);
        card.entity = {};
    }
    if (card.mi) {
        engine_->destroy(card.mi);
        card.mi = nullptr;
    }
    card.shown = false;
}

void FilamentTextCards::removeCard(uint32_t id) {
    const auto it = cards_.find(id);
    if (it == cards_.end()) return;
    destroyCard(it->second);
    cards_.erase(it);
}

void FilamentTextCards::removeCardsForTexture(uint32_t handle) {
    for (auto it = cards_.begin(); it != cards_.end();) {
        if (it->second.texture_handle == handle) {
            destroyCard(it->second);
            it = cards_.erase(it);
        } else {
            ++it;
        }
    }
}

void FilamentTextCards::upload(Texture& texture,
                               const waterengine::script::TextTextureSlot& slot) {
    const size_t bytes = size_t(slot.width) * size_t(slot.height) * 4u;
    auto* copy = new uint8_t[bytes];
    std::memcpy(copy, slot.rgba.data(), bytes);
    texture.setImage(*engine_, 0, Texture::PixelBufferDescriptor(
        copy, bytes, Texture::Format::RGBA, Texture::Type::UBYTE,
        [](void* p, size_t, void*) { delete[] static_cast<uint8_t*>(p); }));
}

bool FilamentTextCards::ensureTexture(uint32_t handle,
                                      const waterengine::script::TextTextureSlot& slot) {
    if (!slotValid(slot)) return false;
    const int w = slot.width, h = slot.height;
    auto it = textures_.find(handle);
    if (it != textures_.end()) {
        if (it->second.width == w && it->second.height == h) {
            if (it->second.version != slot.version) {
                upload(*it->second.texture, slot);
                it->second.version = slot.version;
                ++updates_;
            }
            return true;
        }
        // Size changes require a new Filament texture; unbind every card first.
        removeCardsForTexture(handle);
        engine_->destroy(it->second.texture);
        textures_.erase(it);
    }
    Texture* texture = Texture::Builder()
        .width(uint32_t(w)).height(uint32_t(h)).levels(1)
        .format(Texture::InternalFormat::SRGB8_A8)
        .sampler(Texture::Sampler::SAMPLER_2D)
        .build(*engine_);
    if (!texture) return false;
    upload(*texture, slot);
    textures_.emplace(handle, GpuTexture{texture, w, h, slot.version});
    ++uploads_;
    return true;
}

FilamentTextCards::Card FilamentTextCards::createCard(uint32_t id) {
    Card card;
    card.entity = utils::EntityManager::get().create();
    card.mi = material_->createInstance();
    RenderableManager::Builder(1)
        .boundingBox({{0.0f, 0.0f, 0.0f}, {0.5f, 0.5f, 0.02f}})
        .material(0, card.mi)
        .geometry(0, RenderableManager::PrimitiveType::TRIANGLES, vb_, ib_)
        .culling(false)
        .castShadows(false)
        .receiveShadows(false)
        .build(*engine_, card.entity);
    auto& tm = engine_->getTransformManager();
    tm.create(card.entity);
    return card;
}

void FilamentTextCards::applyTransform(const Card& card) {
    float yaw = card.yaw_deg * deg_to_rad;
    if (card.billboard) {
        yaw = std::atan2(camera_eye_[0] - card.x, camera_eye_[2] - card.z);
    }
    const mat4f rotation =
        mat4f::rotation(yaw, float3{0.0f, 1.0f, 0.0f}) *
        mat4f::rotation(card.pitch_deg * deg_to_rad, float3{1.0f, 0.0f, 0.0f}) *
        mat4f::rotation(card.roll_deg * deg_to_rad, float3{0.0f, 0.0f, 1.0f});
    const mat4f transform =
        mat4f::translation(float3{card.x, card.y, card.z}) * rotation *
        mat4f::scaling(float3{card.width_cm * 0.01f, card.height_cm * 0.01f, 1.0f});
    auto& tm = engine_->getTransformManager();
    const auto instance = tm.getInstance(card.entity);
    if (instance) tm.setTransform(instance, transform);
}

void FilamentTextCards::applyCard(Card& card, const waterengine::script::TextCardCue& cue,
                                  const GpuTexture& texture) {
    card.texture_handle = cue.texture;
    card.x = cue.x; card.y = cue.y; card.z = cue.z;
    card.width_cm = cue.width_cm; card.height_cm = cue.height_cm;
    card.yaw_deg = cue.yaw_deg; card.pitch_deg = cue.pitch_deg; card.roll_deg = cue.roll_deg;
    card.billboard = cue.billboard;
    const TextureSampler sampler(TextureSampler::MinFilter::LINEAR, TextureSampler::MagFilter::LINEAR,
                                 TextureSampler::WrapMode::CLAMP_TO_EDGE);
    card.mi->setParameter("textMap", texture.texture, sampler);
    card.mi->setParameter("colorFactor", float4{1.0f, 1.0f, 1.0f, cue.opacity});
    applyTransform(card);
    if (!card.shown) {
        scene_->addEntity(card.entity);
        card.shown = true;
    }
}

void FilamentTextCards::sync(const std::vector<waterengine::script::TextCardCue>& cues,
                             const std::map<uint32_t, waterengine::script::TextTextureSlot>& textures,
                             bool visible) {
    if (!initialized_ || !engine_ || !scene_) return;
    if (!visible || cues.empty()) {
        if (!cards_.empty() || !textures_.empty()) reset();
        else active_ = 0;
        return;
    }

    std::map<uint32_t, const waterengine::script::TextCardCue*> cue_by_id;
    for (const auto& cue : cues) cue_by_id[cue.id] = &cue;
    // A card without a cue this frame is removed completely (full snapshot).
    for (auto it = cards_.begin(); it != cards_.end();) {
        if (!cue_by_id.contains(it->first)) {
            destroyCard(it->second);
            it = cards_.erase(it);
        } else {
            ++it;
        }
    }
    // Released handles: unbind cards first, then release GPU textures.
    for (auto it = textures_.begin(); it != textures_.end();) {
        if (!textures.contains(it->first)) {
            removeCardsForTexture(it->first);
            engine_->destroy(it->second.texture);
            it = textures_.erase(it);
        } else {
            ++it;
        }
    }
    // Create or update all live GPU textures before binding cards.
    for (const auto& [handle, slot] : textures) {
        if (!ensureTexture(handle, slot)) removeCardsForTexture(handle);
    }

    size_t shown = 0;
    for (const auto& cue : cues) {
        if (!cue.visible) {
            const auto existing = cards_.find(cue.id);
            if (existing != cards_.end() && existing->second.shown) {
                scene_->remove(existing->second.entity);
                existing->second.shown = false;
            }
            continue;
        }
        const auto texture = textures_.find(cue.texture);
        if (texture == textures_.end() || !texture->second.texture) {
            removeCard(cue.id);
            continue;
        }
        auto card = cards_.find(cue.id);
        if (card == cards_.end()) {
            if (cards_.size() >= max_cards) continue;
            card = cards_.emplace(cue.id, createCard(cue.id)).first;
        }
        applyCard(card->second, cue, texture->second);
        ++shown;
    }
    active_ = shown;
}

void FilamentTextCards::updateCamera(float x, float y, float z) {
    camera_eye_ = {x, y, z};
    if (!initialized_ || !engine_) return;
    for (auto& [id, card] : cards_) {
        if (card.shown && card.billboard) applyTransform(card);
    }
}

} // namespace desktop