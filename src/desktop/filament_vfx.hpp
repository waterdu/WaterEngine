#pragma once

#include "waterengine/vfx/vfx_runtime.hpp"

#include <filament/Engine.h>
#include <filament/IndexBuffer.h>
#include <filament/Material.h>
#include <filament/MaterialInstance.h>
#include <filament/Scene.h>
#include <filament/Texture.h>
#include <filament/TextureSampler.h>
#include <filament/VertexBuffer.h>
#include <math/vec3.h>
#include <utils/Entity.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace desktop {

// Opt-in direct-view particles: not visible to water's existing auxiliary
// cameras (default Filament layer 0). Other pooled VFX keep their old route.
inline constexpr uint8_t main_only_vfx_layer=0x08;

struct FilamentVfxPoolConfig {
    size_t billboard_capacity = 32;
    size_t trail_capacity = 32;
    size_t beam_capacity = 16;
    size_t quad_capacity = 8;
    size_t ring_capacity = 16;
    size_t crescent_capacity = 16;
    size_t octahedron_capacity = 48;
    size_t disc_capacity = 16;
    size_t prism_capacity = 0; // optional per prism topology
    size_t slash_triple_capacity = 0;
};

struct FilamentVfxStats {
    size_t rendered = 0;
    size_t dropped = 0;
};

// Bounded, zero-per-frame-allocation Filament renderer for waterengine::vfx::VfxDrawItem.
// Supports Billboard (camera-facing), Mesh (Quad/Ring/Crescent/Octahedron/Disc),
// Trail (crossed volumetric ribbon), and Beam (crossed directional ribbon),
// with sprite-sheet UV rects, HDR Bloom emissive, and alpha/additive blending.
class FilamentVfxRenderer {
public:
    static constexpr size_t kMaxTextureSlots = 16;

    FilamentVfxRenderer() = default;
    ~FilamentVfxRenderer() = default;

    FilamentVfxRenderer(const FilamentVfxRenderer&) = delete;
    FilamentVfxRenderer& operator=(const FilamentVfxRenderer&) = delete;

    // Initializes shared GPU geometries and pre-allocated bounded entity pools.
    // `material_path` should point to compiled `vfx_unlit.filamat`.
    // `fallback_white` is borrowed (must outlive renderer until shutdown()).
    bool init(filament::Engine& engine,
              filament::Scene& scene,
              const std::string& material_path,
              filament::Texture* fallback_white,
              FilamentVfxPoolConfig cfg = {});

    // Registers an optional borrowed texture for `slot` (1..kMaxTextureSlots-1).
    bool set_texture_slot(uint16_t slot, filament::Texture* texture) noexcept;

    // Uploads transforms and material parameters for all draw items; hides unused slots.
    // Zero heap or GPU allocations.
    FilamentVfxStats sync(std::span<const waterengine::vfx::VfxDrawItem> items,
                          filament::math::float3 camera_eye) noexcept;

    bool wants_soft_depth() const noexcept { return wants_soft_depth_; }
    void bind_soft_depth(filament::Texture* depth) noexcept;
    void bind_style_field(filament::Texture* field) noexcept;
    // Hides every pooled entity immediately.
    void hide_all() noexcept;

    // Destroys all entities, material instances, GPU buffers, and owned material.
    void shutdown() noexcept;

    bool initialized() const noexcept { return initialized_; }

private:
    struct SharedGeometry {
        filament::VertexBuffer* vb = nullptr;
        filament::IndexBuffer* ib = nullptr;
        uint32_t index_count = 0;
    };

    struct PoolSlot {
        utils::Entity entity{};
        filament::MaterialInstance* mi = nullptr;
        float soft_depth_m{};
        float bound_soft_m{};
        filament::Texture* bound_depth{};
        filament::Texture* bound_style{};
        uint16_t bound_texture_slot = 0;
        uint8_t layer_mask = 1;
    };

    struct SubPool {
        std::vector<PoolSlot> slots;
        size_t used = 0;
    };

    bool build_shared_geometries(bool prisms, bool slash_triple);
    bool allocate_subpool(SubPool& pool, const SharedGeometry& geom, size_t capacity);
    void apply_material_params(PoolSlot& slot, const waterengine::vfx::VfxDrawItem& item) noexcept;
    void destroy_subpool(SubPool& pool) noexcept;
    void destroy_geometry(SharedGeometry& geom) noexcept;

    filament::Engine* engine_ = nullptr;
    filament::Scene* scene_ = nullptr;
    filament::Material* material_ = nullptr;
    filament::Texture* fallback_white_ = nullptr;
    filament::TextureSampler sampler_{};
    std::array<filament::Texture*, kMaxTextureSlots> textures_{};

    SharedGeometry geom_quad_{};
    SharedGeometry geom_ribbon_{};
    SharedGeometry geom_ring_{};
    SharedGeometry geom_crescent_{};
    SharedGeometry geom_slash_triple_{};
    SharedGeometry geom_octa_{};
    SharedGeometry geom_disc_{};
    std::array<SharedGeometry,4> geom_prisms_{};

    SubPool pool_billboard_{};
    SubPool pool_trail_{};
    SubPool pool_beam_{};
    SubPool pool_quad_{};
    SubPool pool_ring_{};
    SubPool pool_crescent_{};
    SubPool pool_slash_triple_{};
    SubPool pool_octa_{};
    SubPool pool_disc_{};
    std::array<SubPool,4> pool_prisms_{};

    filament::Texture* style_field_{};
    bool wants_soft_depth_{};
    bool initialized_ = false;
};

} // namespace desktop
