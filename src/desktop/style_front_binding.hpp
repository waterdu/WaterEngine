#pragma once
#include <filament/Material.h>
#include <filament/MaterialInstance.h>
#include <filament/Texture.h>
#include <filament/TextureSampler.h>

namespace desktop {
inline void bind_world_style(filament::MaterialInstance* mi,filament::Texture* texture,filament::Texture* inactive) {
    if(!mi||!mi->getMaterial()->hasParameter("styleEnabled"))return;
    mi->setParameter("styleEnabled",texture?1.f:0.f);
    if(auto* src=texture?texture:inactive)
        mi->setParameter("styleField",src,filament::TextureSampler(filament::TextureSampler::MinFilter::NEAREST,
                    filament::TextureSampler::MagFilter::NEAREST,filament::TextureSampler::WrapMode::CLAMP_TO_EDGE));
}
}
