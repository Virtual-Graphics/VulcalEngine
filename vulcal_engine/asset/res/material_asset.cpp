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
constexpr std::uint32_t version   = 2;
constexpr std::uint64_t file_size = magic.size() + sizeof(std::uint32_t) + 9 * sizeof(float);

void validate(const vulchovy::render::Material& material) {
    for (const float value: { material.albedo_.x, material.albedo_.y, material.albedo_.z,
                              material.metallic_, material.roughness_, material.ao_,
                              material.emissive_.x, material.emissive_.y, material.emissive_.z }) {
        if (!std::isfinite(value)) throw std::invalid_argument("Material values must be finite");
    }
    if (material.metallic_ < 0.0f || material.metallic_ > 1.0f) throw std::invalid_argument("Material metallic must be in [0, 1]");
    if (material.roughness_ < 0.0f || material.roughness_ > 1.0f) throw std::invalid_argument("Material roughness must be in [0, 1]");
    if (material.ao_ < 0.0f || material.ao_ > 1.0f) throw std::invalid_argument("Material ao must be in [0, 1]");
    if (material.emissive_.x < 0.0f || material.emissive_.y < 0.0f || material.emissive_.z < 0.0f) {
        throw std::invalid_argument("Material emissive cannot be negative");
    }
}

} // namespace

vulchovy::render::Material MaterialAsset::read(const std::filesystem::path& path) {
    base::log::debug("[asset][material] reading {}", path.string());
    const auto absolute = std::filesystem::absolute(path);
    const resource::DirectoryProvider resources(absolute.parent_path());
    return read(resources.read_binary(base::path_to_utf8(absolute.filename())));
}

vulchovy::render::Material MaterialAsset::read(std::span<const std::byte> data) {
    const std::string bytes(reinterpret_cast<const char*>(data.data()), data.size());
    std::istringstream input(bytes, std::ios::binary);
    if (!input) throw std::runtime_error("Could not read runtime material data");

    std::array<char, magic.size()> file_magic{};
    input.read(file_magic.data(), static_cast<std::streamsize>(file_magic.size()));
    if (!input || file_magic != magic) throw std::runtime_error("Invalid runtime material data");
    if (base::binary::read_u32_le(input) != version) throw std::runtime_error("Unsupported runtime material version");

    vulchovy::render::Material material;
    material.albedo_    = { base::binary::read_float_le(input), base::binary::read_float_le(input), base::binary::read_float_le(input) };
    material.metallic_  = base::binary::read_float_le(input);
    material.roughness_ = base::binary::read_float_le(input);
    material.ao_        = base::binary::read_float_le(input);
    material.emissive_  = { base::binary::read_float_le(input), base::binary::read_float_le(input), base::binary::read_float_le(input) };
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

void MaterialAsset::write(const std::filesystem::path& path, const vulchovy::render::Material& material) {
    validate(material);
    base::log::debug("[asset][material] writing {} (version {})", path.string(), version);
    if (!path.parent_path().empty()) std::filesystem::create_directories(path.parent_path());

    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) throw std::runtime_error("Could not create runtime material file: " + path.string());
    output.write(magic.data(), static_cast<std::streamsize>(magic.size()));
    base::binary::write_u32_le(output, version);
    for (const float value: { material.albedo_.x, material.albedo_.y, material.albedo_.z,
                              material.metallic_, material.roughness_, material.ao_,
                              material.emissive_.x, material.emissive_.y, material.emissive_.z }) {
        base::binary::write_float_le(output, value);
    }
    if (!output) throw std::runtime_error("Could not write runtime material file: " + path.string());
}

} // namespace vulcal::asset
