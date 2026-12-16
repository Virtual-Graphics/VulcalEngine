#include "asset/res/material_asset.h"

#include "base/binary_io.h"
#include "base/logger.h"
#include "base/path_utils.h"
#include "resource/directory_provider.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace vulcal::asset {
namespace {

constexpr std::array<char, 8> magic{ 'V', 'U', 'L', 'M', 'A', 'T', 'C', '\0' };
constexpr std::uint32_t version = 3;
// magic(8) + version(4) + 11 floats(44) + 5 texture IDs(40) + alpha_mode(4) + alpha_cutoff(4) + double_sided(4) = 108 bytes
constexpr std::uint64_t file_size =
        magic.size() + sizeof(std::uint32_t) + 11 * sizeof(float) + 5 * sizeof(std::uint64_t) +
        sizeof(std::uint32_t) + sizeof(float) + sizeof(std::uint32_t);

void validate(const MaterialData& material) {
    for (const float value: { material.base_color_factor_.x, material.base_color_factor_.y, material.base_color_factor_.z,
                              material.base_color_factor_.w, material.metallic_factor_, material.roughness_factor_,
                              material.normal_scale_, material.occlusion_strength_,
                              material.emissive_factor_.x, material.emissive_factor_.y, material.emissive_factor_.z,
                              material.alpha_cutoff_ }) {
        if (!std::isfinite(value)) throw std::invalid_argument("Material values must be finite");
    }
    if (material.base_color_factor_.w < 0.0f || material.base_color_factor_.w > 1.0f) {
        throw std::invalid_argument("Material base color alpha must be in [0, 1]");
    }
    if (material.metallic_factor_ < 0.0f || material.metallic_factor_ > 1.0f) {
        throw std::invalid_argument("Material metallic must be in [0, 1]");
    }
    if (material.roughness_factor_ < 0.0f || material.roughness_factor_ > 1.0f) {
        throw std::invalid_argument("Material roughness must be in [0, 1]");
    }
    if (material.normal_scale_ < 0.0f) {
        throw std::invalid_argument("Material normal scale cannot be negative");
    }
    if (material.occlusion_strength_ < 0.0f || material.occlusion_strength_ > 1.0f) {
        throw std::invalid_argument("Material occlusion strength must be in [0, 1]");
    }
    if (material.emissive_factor_.x < 0.0f || material.emissive_factor_.y < 0.0f || material.emissive_factor_.z < 0.0f) {
        throw std::invalid_argument("Material emissive cannot be negative");
    }
    if (material.alpha_cutoff_ < 0.0f || material.alpha_cutoff_ > 1.0f) {
        throw std::invalid_argument("Material alpha cutoff must be in [0, 1]");
    }
    if (material.alpha_mode_ != vulchovy::render::AlphaMode::Opaque &&
        material.alpha_mode_ != vulchovy::render::AlphaMode::Mask &&
        material.alpha_mode_ != vulchovy::render::AlphaMode::Blend) {
        throw std::invalid_argument("Unsupported material alpha mode");
    }
}

} // namespace

MaterialData MaterialAsset::read(const std::filesystem::path& path) {
    base::log::debug("[asset][material] reading {}", path.string());
    const auto absolute = std::filesystem::absolute(path);
    const resource::DirectoryProvider resources(absolute.parent_path());
    return read(resources.read_binary(base::path_to_utf8(absolute.filename())));
}

MaterialData MaterialAsset::read(std::span<const std::byte> data) {
    const std::string bytes(reinterpret_cast<const char*>(data.data()), data.size());
    std::istringstream input(bytes, std::ios::binary);
    if (!input) throw std::runtime_error("Could not read runtime material data");

    std::array<char, magic.size()> file_magic{};
    input.read(file_magic.data(), static_cast<std::streamsize>(file_magic.size()));
    if (!input || file_magic != magic) throw std::runtime_error("Invalid runtime material data");
    if (base::binary::read_u32_le(input) != version) throw std::runtime_error("Unsupported runtime material version");

    MaterialData material;
    material.base_color_factor_  = { base::binary::read_float_le(input), base::binary::read_float_le(input),
                                     base::binary::read_float_le(input), base::binary::read_float_le(input) };
    material.metallic_factor_    = base::binary::read_float_le(input);
    material.roughness_factor_   = base::binary::read_float_le(input);
    material.normal_scale_       = base::binary::read_float_le(input);
    material.occlusion_strength_ = base::binary::read_float_le(input);
    material.emissive_factor_    = { base::binary::read_float_le(input), base::binary::read_float_le(input),
                                     base::binary::read_float_le(input) };

    material.base_color_texture_         = TextureAssetID{ base::binary::read_u64_le(input) };
    material.metallic_roughness_texture_ = TextureAssetID{ base::binary::read_u64_le(input) };
    material.normal_texture_             = TextureAssetID{ base::binary::read_u64_le(input) };
    material.occlusion_texture_          = TextureAssetID{ base::binary::read_u64_le(input) };
    material.emissive_texture_           = TextureAssetID{ base::binary::read_u64_le(input) };

    const auto alpha_mode_raw = base::binary::read_u32_le(input);
    if (alpha_mode_raw > static_cast<std::uint32_t>(vulchovy::render::AlphaMode::Blend)) {
        throw std::runtime_error("Unsupported runtime material alpha mode");
    }
    material.alpha_mode_   = static_cast<vulchovy::render::AlphaMode>(alpha_mode_raw);
    material.alpha_cutoff_ = base::binary::read_float_le(input);
    const auto double_raw  = base::binary::read_u32_le(input);
    if (double_raw > 1u) {
        throw std::runtime_error("Invalid runtime material double_sided flag");
    }
    material.double_sided_ = double_raw != 0u;

    if (input.peek() != std::char_traits<char>::eof() || data.size() != file_size)
        throw std::runtime_error("Invalid runtime material size");

    try {
        validate(material);
    } catch (const std::invalid_argument& error) {
        throw std::runtime_error("Invalid runtime material values: " + std::string(error.what()));
    }
    base::log::debug("[asset][material] read runtime data (version {}, {} bytes)", version, file_size);
    return material;
}

void MaterialAsset::write(const std::filesystem::path& path, const MaterialData& material) {
    validate(material);
    base::log::debug("[asset][material] writing {} (version {})", path.string(), version);
    if (!path.parent_path().empty()) std::filesystem::create_directories(path.parent_path());

    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) throw std::runtime_error("Could not create runtime material file: " + path.string());
    output.write(magic.data(), static_cast<std::streamsize>(magic.size()));
    base::binary::write_u32_le(output, version);
    for (const float value: { material.base_color_factor_.x, material.base_color_factor_.y, material.base_color_factor_.z,
                              material.base_color_factor_.w, material.metallic_factor_, material.roughness_factor_,
                              material.normal_scale_, material.occlusion_strength_,
                              material.emissive_factor_.x, material.emissive_factor_.y, material.emissive_factor_.z }) {
        base::binary::write_float_le(output, value);
    }
    for (const auto& tex: { material.base_color_texture_, material.metallic_roughness_texture_, material.normal_texture_,
                            material.occlusion_texture_, material.emissive_texture_ }) {
        base::binary::write_u64_le(output, tex.value());
    }
    base::binary::write_u32_le(output, static_cast<std::uint32_t>(material.alpha_mode_));
    base::binary::write_float_le(output, material.alpha_cutoff_);
    base::binary::write_u32_le(output, material.double_sided_ ? 1u : 0u);
    if (!output) throw std::runtime_error("Could not write runtime material file: " + path.string());
}

} // namespace vulcal::asset
