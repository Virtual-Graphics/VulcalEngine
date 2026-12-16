#include "asset/res/texture_asset.h"

#include "base/binary_io.h"
#include "base/logger.h"
#include "base/path_utils.h"
#include "resource/directory_provider.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>

namespace vulcal::asset {
namespace {

constexpr std::array<char, 8> magic{ 'V', 'U', 'L', 'T', 'E', 'X', '\0', '\0' };
constexpr std::uint32_t version     = 1;
// magic(8) + version(4) + width(4) + height(4) + format(4) + wrap_u(4) + wrap_v(4) + min_filter(4) + mag_filter(4) + generate_mipmaps(4) + max_anisotropy(4) + data_size(8) = 56
constexpr std::uint64_t header_size =
        magic.size() + sizeof(std::uint32_t) + 8 * sizeof(std::uint32_t) + sizeof(float) + sizeof(std::uint64_t);

std::uint64_t bytes_per_pixel(vulchovy::render::TextureFormat format) {
    switch (format) {
        case vulchovy::render::TextureFormat::RGBA8_UNORM:
        case vulchovy::render::TextureFormat::RGBA8_SRGB:  return 4;
        case vulchovy::render::TextureFormat::RGBA32Float: return 16;
    }
    throw std::invalid_argument("Unsupported texture format");
}

std::uint64_t expected_data_size(std::uint32_t width, std::uint32_t height, vulchovy::render::TextureFormat format) {
    if (width == 0 || height == 0) {
        throw std::invalid_argument("Texture dimensions must be non-zero");
    }

    const auto bpp     = bytes_per_pixel(format);
    constexpr auto max = std::numeric_limits<std::uint64_t>::max();
    const auto pixels  = static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(height);
    if (pixels > max / bpp) {
        throw std::runtime_error("Texture is too large");
    }
    return pixels * bpp;
}

void validate(const vulchovy::render::TextureData& texture) {
    const auto expected = expected_data_size(texture.width_, texture.height_, texture.format_);
    if (texture.pixels_.size() != expected) {
        throw std::invalid_argument("Texture pixel data has an invalid size");
    }
    if (!std::isfinite(texture.max_anisotropy_) || texture.max_anisotropy_ < 1.0f) {
        throw std::invalid_argument("Texture max_anisotropy must be finite and >= 1.0");
    }
}

} // namespace

vulchovy::render::TextureData TextureAsset::read(const std::filesystem::path& path) {
    base::log::debug("[asset][texture] reading {}", path.string());
    const auto absolute = std::filesystem::absolute(path);
    const resource::DirectoryProvider resources(absolute.parent_path());
    return read(resources.read_binary(base::path_to_utf8(absolute.filename())));
}

vulchovy::render::TextureData TextureAsset::read(std::span<const std::byte> data) {
    const std::string bytes(reinterpret_cast<const char*>(data.data()), data.size());
    std::istringstream input(bytes, std::ios::binary);
    if (!input) {
        throw std::runtime_error("Could not read runtime texture data");
    }

    std::array<char, magic.size()> file_magic{};
    input.read(file_magic.data(), static_cast<std::streamsize>(file_magic.size()));
    if (!input || file_magic != magic) {
        throw std::runtime_error("Invalid runtime texture data");
    }
    if (base::binary::read_u32_le(input) != version) {
        throw std::runtime_error("Unsupported runtime texture version");
    }

    const auto width            = base::binary::read_u32_le(input);
    const auto height           = base::binary::read_u32_le(input);
    const auto format           = base::binary::read_u32_le(input);
    const auto wrap_u           = base::binary::read_u32_le(input);
    const auto wrap_v           = base::binary::read_u32_le(input);
    const auto min_filter       = base::binary::read_u32_le(input);
    const auto mag_filter       = base::binary::read_u32_le(input);
    const auto generate_mipmaps = base::binary::read_u32_le(input);
    const auto max_anisotropy   = base::binary::read_float_le(input);
    const auto data_size        = base::binary::read_u64_le(input);

    vulchovy::render::TextureFormat parsed_format{};
    if (format == static_cast<std::uint32_t>(vulchovy::render::TextureFormat::RGBA8_UNORM)) {
        parsed_format = vulchovy::render::TextureFormat::RGBA8_UNORM;
    } else if (format == static_cast<std::uint32_t>(vulchovy::render::TextureFormat::RGBA8_SRGB)) {
        parsed_format = vulchovy::render::TextureFormat::RGBA8_SRGB;
    } else if (format == static_cast<std::uint32_t>(vulchovy::render::TextureFormat::RGBA32Float)) {
        parsed_format = vulchovy::render::TextureFormat::RGBA32Float;
    } else {
        throw std::runtime_error("Unsupported runtime texture format");
    }
    if (wrap_u > static_cast<std::uint32_t>(vulchovy::render::TextureWrap::ClampToEdge) ||
        wrap_v > static_cast<std::uint32_t>(vulchovy::render::TextureWrap::ClampToEdge) ||
        min_filter > static_cast<std::uint32_t>(vulchovy::render::TextureFilter::Linear) ||
        mag_filter > static_cast<std::uint32_t>(vulchovy::render::TextureFilter::Linear) ||
        generate_mipmaps > 1u || !std::isfinite(max_anisotropy) || max_anisotropy < 1.0f) {
        throw std::runtime_error("Unsupported runtime texture sampler parameters");
    }

    std::uint64_t expected_size = 0;
    try {
        expected_size = expected_data_size(width, height, parsed_format);
    } catch (const std::exception& error) {
        throw std::runtime_error("Invalid runtime texture dimensions: " + std::string(error.what()));
    }
    if (data_size != expected_size) {
        throw std::runtime_error("Invalid runtime texture data size");
    }

    if (data.size() < header_size || data.size() - header_size != data_size || data_size > std::numeric_limits<std::size_t>::max()) {
        throw std::runtime_error("Invalid runtime texture file size");
    }

    vulchovy::render::TextureData texture;
    texture.width_            = width;
    texture.height_           = height;
    texture.format_           = parsed_format;
    texture.wrap_u_           = static_cast<vulchovy::render::TextureWrap>(wrap_u);
    texture.wrap_v_           = static_cast<vulchovy::render::TextureWrap>(wrap_v);
    texture.min_filter_       = static_cast<vulchovy::render::TextureFilter>(min_filter);
    texture.mag_filter_       = static_cast<vulchovy::render::TextureFilter>(mag_filter);
    texture.generate_mipmaps_ = generate_mipmaps != 0u;
    texture.max_anisotropy_   = max_anisotropy;
    texture.pixels_.resize(static_cast<std::size_t>(data_size));
    input.read(reinterpret_cast<char*>(texture.pixels_.data()), static_cast<std::streamsize>(data_size));
    if (!input) {
        throw std::runtime_error("Could not read runtime texture pixels");
    }

    base::log::debug("[asset][texture] read runtime data (version {}, {}x{}, {} bytes)", version, texture.width_, texture.height_,
                     data_size);
    return texture;
}

void TextureAsset::write(const std::filesystem::path& path, const vulchovy::render::TextureData& texture) {
    validate(texture);
    base::log::debug("[asset][texture] writing {} (version {}, {}x{})", path.string(), version, texture.width_, texture.height_);

    if (!path.parent_path().empty()) {
        std::filesystem::create_directories(path.parent_path());
    }

    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) {
        throw std::runtime_error("Could not create runtime texture file: " + path.string());
    }

    output.write(magic.data(), static_cast<std::streamsize>(magic.size()));
    base::binary::write_u32_le(output, version);
    base::binary::write_u32_le(output, texture.width_);
    base::binary::write_u32_le(output, texture.height_);
    base::binary::write_u32_le(output, static_cast<std::uint32_t>(texture.format_));
    base::binary::write_u32_le(output, static_cast<std::uint32_t>(texture.wrap_u_));
    base::binary::write_u32_le(output, static_cast<std::uint32_t>(texture.wrap_v_));
    base::binary::write_u32_le(output, static_cast<std::uint32_t>(texture.min_filter_));
    base::binary::write_u32_le(output, static_cast<std::uint32_t>(texture.mag_filter_));
    base::binary::write_u32_le(output, texture.generate_mipmaps_ ? 1u : 0u);
    base::binary::write_float_le(output, texture.max_anisotropy_);
    base::binary::write_u64_le(output, texture.pixels_.size());
    output.write(reinterpret_cast<const char*>(texture.pixels_.data()), static_cast<std::streamsize>(texture.pixels_.size()));
    if (!output) {
        throw std::runtime_error("Could not write runtime texture file: " + path.string());
    }
}

} // namespace vulcal::asset
