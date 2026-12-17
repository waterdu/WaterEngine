#include "scene.hpp"
#include "island.hpp"

#include <filament/Camera.h>
#include <filament/IndexBuffer.h>
#include <filament/Material.h>
#include <filament/Texture.h>
#include <filament/TextureSampler.h>
#include <filament/RenderableManager.h>
#include <filament/Scene.h>
#include <filament/VertexBuffer.h>
#include <filament/View.h>
#include <filament/Viewport.h>
#include <utils/EntityManager.h>
#include <algorithm>
#include <cmath>
#include <numeric>

namespace sample {
using namespace filament;

Scene::Scene(Engine& engine) : engine_(engine) {
    cameraEntity_ = utils::EntityManager::get().create();
    camera_ = engine_.createCamera(cameraEntity_);
    scene_ = engine_.createScene();
    view_ = engine_.createView();
    view_->setScene(scene_);
    view_->setCamera(camera_);
    view_->setPostProcessingEnabled(false);
    view_->setMultiSampleAntiAliasingOptions({.enabled = true, .sampleCount = 4});
}

bool Scene::addIsland(std::span<const char> package) {
    return load(package,false);
}

bool Scene::addBoard(std::span<const char> package) {
    return load(package,true);
}

void Scene::upload(std::vector<uint32_t> pixels) {
    // Keep this frame alive until the asynchronous driver has consumed it.
    auto* frame = new std::vector<uint32_t>(std::move(pixels));
    texture_->setImage(engine_, 0, Texture::PixelBufferDescriptor(frame->data(),
        frame->size()*4, Texture::Format::RGBA, Texture::Type::UBYTE, 1, 0, 0, 0,
        [](void*, size_t, void* data) { delete static_cast<std::vector<uint32_t>*>(data); }, frame));
}

bool Scene::load(std::span<const char> package, bool board) {
    if (package.empty() || material_) return false;
    material_ = Material::Builder().package(package.data(), package.size()).build(engine_);
    if (!material_) return false;

    std::vector<Vertex> mesh;
    if (board) {
        view_->setMultiSampleAntiAliasingOptions({.enabled=false});
        texture_ = Texture::Builder().width(1280).height(720).levels(1)
                .format(Texture::InternalFormat::RGBA8).build(engine_);
        material_->setDefaultParameter("board",texture_,TextureSampler(TextureSampler::MagFilter::LINEAR));
        constexpr float w = 16.f/9;
        Vertex a{{-w,1,0},{0,0,0}}, b{{-w,-1,0},{0,1,0}};
        Vertex c{{w,-1,0},{1,1,0}}, d{{w,1,0},{1,0,0}};
        mesh = {a,b,c,a,c,d};
    } else mesh = makeIsland();
    const auto count = static_cast<uint32_t>(mesh.size());
    std::vector<uint32_t> order(count);
    std::iota(order.begin(), order.end(), 0u);
    vertices_ = VertexBuffer::Builder()
            .vertexCount(count).bufferCount(1)
            .attribute(VertexAttribute::POSITION, 0, VertexBuffer::AttributeType::FLOAT3,
                    offsetof(Vertex, position), sizeof(Vertex))
            .attribute(VertexAttribute::COLOR, 0, VertexBuffer::AttributeType::FLOAT3,
                    offsetof(Vertex, color), sizeof(Vertex))
            .build(engine_);
    indices_ = IndexBuffer::Builder().indexCount(count)
            .bufferType(IndexBuffer::IndexType::UINT).build(engine_);
    vertices_->setBufferAt(engine_, 0, {mesh.data(), mesh.size() * sizeof(Vertex)});
    indices_->setBuffer(engine_, {order.data(), order.size() * sizeof(uint32_t)});
    engine_.flushAndWait(); // Upload once before releasing the local vectors.

    model_ = utils::EntityManager::get().create();
    auto result = RenderableManager::Builder(1)
            .boundingBox({{0, 0, 0}, {2.5f, 2.5f, 2.5f}})
            .material(0, material_->getDefaultInstance())
            .geometry(0, RenderableManager::PrimitiveType::TRIANGLES, vertices_, indices_)
            .build(engine_, model_);
    if (result != RenderableManager::Builder::Success) return false;
    scene_->addEntity(model_);
    return true;
}

void Scene::setCamera(unsigned width, unsigned height, float yaw, float pitch, float zoom) {
    view_->setViewport({0, 0, width, height});
    const double aspect = double(width) / height;
    const double extent = texture_ ? std::max(1.0,16.0/9/aspect) :
            3.05 / zoom / std::min(1.0, aspect);
    camera_->setProjection(Camera::Projection::ORTHO, -extent * aspect, extent * aspect,
            -extent, extent, 0.1, 30.0);
    const double radius = 9.0 * std::cos(pitch);
    camera_->lookAt({radius * std::sin(yaw), 9.0 * std::sin(pitch), radius * std::cos(yaw)},
            {0, 0, 0});
}

Scene::~Scene() {
    engine_.destroy(view_);
    engine_.destroy(scene_);
    if (model_) {
        engine_.destroy(model_);
        utils::EntityManager::get().destroy(model_);
    }
    if (indices_) engine_.destroy(indices_);
    if (vertices_) engine_.destroy(vertices_);
    if (material_) engine_.destroy(material_);
    if (texture_) engine_.destroy(texture_);
    engine_.destroyCameraComponent(cameraEntity_);
    utils::EntityManager::get().destroy(cameraEntity_);
}

} // namespace sample
