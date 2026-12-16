#pragma once

#include "asset/asset_id.h"
#include "render/resources/material.h"

#include <filesystem>
#include <glm/glm.hpp>
#include <span>

namespace vulcal::asset {

struct MaterialData {
    glm::vec4 base_color_factor_{ 0.9f, 0.9f, 0.9f, 1.0f };
    float     metallic_factor_    = 0.0f;
    float     roughness_factor_   = 0.5f;
    float     normal_scale_       = 1.0f;
    float     occlusion_strength_ = 1.0f;
    glm::vec3 emissive_factor_{ 0.0f };

    TextureAssetID base_color_texture_{};
    TextureAssetID metallic_roughness_texture_{};
    TextureAssetID normal_texture_{};
    TextureAssetID occlusion_texture_{};
    TextureAssetID emissive_texture_{};

    vulchovy::render::AlphaMode alpha_mode_   = vulchovy::render::AlphaMode::Opaque;
    float                       alpha_cutoff_ = 0.5f;
    bool                        double_sided_ = false;

    bool operator==(const MaterialData&) const = default;
};

class MaterialAsset {
public:
    static MaterialData read(const std::filesystem::path& path);
    static MaterialData read(std::span<const std::byte> data);
    static void write(const std::filesystem::path& path, const MaterialData& material);
};

} // namespace vulcal::asset
