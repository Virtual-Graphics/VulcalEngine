#include "asset_import/loaders/dds_loader.h"

#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace apps::asset_import {
namespace {

constexpr std::uint32_t kDdsMagic       = 0x20534444u; // "DDS "
constexpr std::uint32_t kDdsHeaderSize  = 124u;
constexpr std::uint32_t kDdsPfSize      = 32u;
constexpr std::uint32_t kDdsDx10Size    = 20u;
constexpr std::uint32_t kDdsdMipMapCount = 0x00020000u;
constexpr std::uint32_t kDdpfFourCC     = 0x00000004u;
constexpr std::uint32_t kDdpfRgb        = 0x00000040u;

constexpr std::uint32_t make_fourcc(char a, char b, char c, char d) noexcept {
    return static_cast<std::uint32_t>(static_cast<std::uint8_t>(a)) |
           (static_cast<std::uint32_t>(static_cast<std::uint8_t>(b)) << 8) |
           (static_cast<std::uint32_t>(static_cast<std::uint8_t>(c)) << 16) |
           (static_cast<std::uint32_t>(static_cast<std::uint8_t>(d)) << 24);
}

constexpr std::uint32_t kFourCC_DXT1 = make_fourcc('D', 'X', 'T', '1');
constexpr std::uint32_t kFourCC_DXT5 = make_fourcc('D', 'X', 'T', '5');
constexpr std::uint32_t kFourCC_ATI1 = make_fourcc('A', 'T', 'I', '1');
constexpr std::uint32_t kFourCC_BC4U = make_fourcc('B', 'C', '4', 'U');
constexpr std::uint32_t kFourCC_ATI2 = make_fourcc('A', 'T', 'I', '2');
constexpr std::uint32_t kFourCC_BC5U = make_fourcc('B', 'C', '5', 'U');
constexpr std::uint32_t kFourCC_DX10 = make_fourcc('D', 'X', '1', '0');

// Standard DXGI_FORMAT values
constexpr std::uint32_t kDxgiR8G8B8A8_UNorm     = 28u;
constexpr std::uint32_t kDxgiR8G8B8A8_UNormSRGB = 29u;
constexpr std::uint32_t kDxgiBC1_UNorm          = 71u;
constexpr std::uint32_t kDxgiBC1_UNormSRGB      = 72u;
constexpr std::uint32_t kDxgiBC3_UNorm          = 77u;
constexpr std::uint32_t kDxgiBC3_UNormSRGB      = 78u;
constexpr std::uint32_t kDxgiBC4_UNorm          = 80u;
constexpr std::uint32_t kDxgiBC5_UNorm          = 83u;
constexpr std::uint32_t kDxgiB8G8R8A8_UNorm     = 87u;
constexpr std::uint32_t kDxgiB8G8R8A8_UNormSRGB = 91u;
constexpr std::uint32_t kDxgiBC7_UNorm          = 98u;
constexpr std::uint32_t kDxgiBC7_UNormSRGB      = 99u;

std::uint32_t read_u32(std::span<const std::byte> data, std::size_t offset) {
    std::uint32_t v = 0;
    std::memcpy(&v, data.data() + offset, sizeof(v));
    return v;
}

} // namespace

bool is_dds_bytes(std::span<const std::byte> data) noexcept {
    return data.size() >= 4 && read_u32(data, 0) == kDdsMagic;
}

vulchovy::render::TextureData load_dds_from_memory(
    std::span<const std::byte> data,
    bool srgb,
    vulchovy::render::TextureWrap wrap_u,
    vulchovy::render::TextureWrap wrap_v,
    vulchovy::render::TextureFilter min_f,
    vulchovy::render::TextureFilter mag_f) {
    if (data.size() < 4u + kDdsHeaderSize) {
        throw std::runtime_error("DDS data is too small to contain header");
    }
    if (read_u32(data, 0) != kDdsMagic) {
        throw std::runtime_error("Invalid DDS magic");
    }

    const std::uint32_t header_size = read_u32(data, 4);
    const std::uint32_t flags       = read_u32(data, 8);
    const std::uint32_t height      = read_u32(data, 12);
    const std::uint32_t width       = read_u32(data, 16);
    const std::uint32_t mip_raw     = read_u32(data, 28);

    const std::uint32_t pf_size     = read_u32(data, 76);
    const std::uint32_t pf_flags    = read_u32(data, 80);
    const std::uint32_t pf_fourcc   = read_u32(data, 84);
    const std::uint32_t pf_bitcount = read_u32(data, 88);
    const std::uint32_t pf_rmask    = read_u32(data, 92);
    const std::uint32_t pf_gmask    = read_u32(data, 96);
    const std::uint32_t pf_bmask    = read_u32(data, 100);
    const std::uint32_t pf_amask    = read_u32(data, 104);

    if (header_size != kDdsHeaderSize || pf_size != kDdsPfSize || width == 0 || height == 0) {
        throw std::runtime_error("Invalid DDS header fields");
    }

    std::size_t payload_offset = 4u + kDdsHeaderSize;
    vulchovy::render::TextureFormat format{};
    bool swizzle_bgra = false;
    bool fill_alpha_opaque = false;

    if ((pf_flags & kDdpfFourCC) != 0 && pf_fourcc == kFourCC_DX10) {
        if (data.size() < payload_offset + kDdsDx10Size) {
            throw std::runtime_error("Truncated DDS DX10 header");
        }
        const std::uint32_t dxgi_format   = read_u32(data, payload_offset);
        const std::uint32_t resource_dim  = read_u32(data, payload_offset + 4);
        const std::uint32_t array_size    = read_u32(data, payload_offset + 12);
        payload_offset += kDdsDx10Size;

        if (resource_dim != 3u /* D3D10_RESOURCE_DIMENSION_TEXTURE2D */ || array_size == 0) {
            throw std::runtime_error("Only 2D DDS textures are supported");
        }

        switch (dxgi_format) {
            case kDxgiBC1_UNorm:
                format = srgb ? vulchovy::render::TextureFormat::BC1_RGBA_SRGB : vulchovy::render::TextureFormat::BC1_RGBA_UNORM;
                break;
            case kDxgiBC1_UNormSRGB:
                format = vulchovy::render::TextureFormat::BC1_RGBA_SRGB;
                break;
            case kDxgiBC3_UNorm:
                format = srgb ? vulchovy::render::TextureFormat::BC3_RGBA_SRGB : vulchovy::render::TextureFormat::BC3_RGBA_UNORM;
                break;
            case kDxgiBC3_UNormSRGB:
                format = vulchovy::render::TextureFormat::BC3_RGBA_SRGB;
                break;
            case kDxgiBC4_UNorm:
                format = vulchovy::render::TextureFormat::BC4_R_UNORM;
                break;
            case kDxgiBC5_UNorm:
                format = vulchovy::render::TextureFormat::BC5_RG_UNORM;
                break;
            case kDxgiBC7_UNorm:
                format = srgb ? vulchovy::render::TextureFormat::BC7_RGBA_SRGB : vulchovy::render::TextureFormat::BC7_RGBA_UNORM;
                break;
            case kDxgiBC7_UNormSRGB:
                format = vulchovy::render::TextureFormat::BC7_RGBA_SRGB;
                break;
            case kDxgiR8G8B8A8_UNorm:
                format = srgb ? vulchovy::render::TextureFormat::RGBA8_SRGB : vulchovy::render::TextureFormat::RGBA8_UNORM;
                break;
            case kDxgiR8G8B8A8_UNormSRGB:
                format = vulchovy::render::TextureFormat::RGBA8_SRGB;
                break;
            case kDxgiB8G8R8A8_UNorm:
                format       = srgb ? vulchovy::render::TextureFormat::RGBA8_SRGB : vulchovy::render::TextureFormat::RGBA8_UNORM;
                swizzle_bgra = true;
                break;
            case kDxgiB8G8R8A8_UNormSRGB:
                format       = vulchovy::render::TextureFormat::RGBA8_SRGB;
                swizzle_bgra = true;
                break;
            default:
                throw std::runtime_error("Unsupported DDS DXGI format: " + std::to_string(dxgi_format));
        }
    } else if ((pf_flags & kDdpfFourCC) != 0) {
        switch (pf_fourcc) {
            case kFourCC_DXT1:
                format = srgb ? vulchovy::render::TextureFormat::BC1_RGBA_SRGB : vulchovy::render::TextureFormat::BC1_RGBA_UNORM;
                break;
            case kFourCC_DXT5:
                format = srgb ? vulchovy::render::TextureFormat::BC3_RGBA_SRGB : vulchovy::render::TextureFormat::BC3_RGBA_UNORM;
                break;
            case kFourCC_ATI1:
            case kFourCC_BC4U:
                format = vulchovy::render::TextureFormat::BC4_R_UNORM;
                break;
            case kFourCC_ATI2:
            case kFourCC_BC5U:
                format = vulchovy::render::TextureFormat::BC5_RG_UNORM;
                break;
            default:
                throw std::runtime_error("Unsupported DDS FourCC format");
        }
    } else if ((pf_flags & kDdpfRgb) != 0 && pf_bitcount == 32u) {
        format = srgb ? vulchovy::render::TextureFormat::RGBA8_SRGB : vulchovy::render::TextureFormat::RGBA8_UNORM;
        if (pf_rmask == 0x00FF0000u && pf_gmask == 0x0000FF00u && pf_bmask == 0x000000FFu) {
            swizzle_bgra      = true;
            fill_alpha_opaque = (pf_amask == 0u);
        } else if (pf_rmask == 0x000000FFu && pf_gmask == 0x0000FF00u && pf_bmask == 0x00FF0000u) {
            swizzle_bgra      = false;
            fill_alpha_opaque = (pf_amask == 0u);
        } else {
            throw std::runtime_error("Unsupported uncompressed 32-bit DDS channel masks");
        }
    } else {
        throw std::runtime_error("Unsupported DDS pixel format");
    }

    const std::uint32_t max_mips  = std::bit_width(std::max(width, height));
    const std::uint32_t mip_count = ((flags & kDdsdMipMapCount) != 0 && mip_raw > 0)
                                        ? std::min(mip_raw, max_mips)
                                        : 1u;

    const std::size_t expected_bytes = vulchovy::render::texture_total_byte_size(format, width, height, mip_count);
    if (data.size() < payload_offset || data.size() - payload_offset < expected_bytes) {
        throw std::runtime_error("DDS pixel payload is truncated");
    }

    vulchovy::render::TextureData tex;
    tex.width_            = width;
    tex.height_           = height;
    tex.mip_levels_       = mip_count;
    tex.format_           = format;
    tex.wrap_u_           = wrap_u;
    tex.wrap_v_           = wrap_v;
    tex.min_filter_       = min_f;
    tex.mag_filter_       = mag_f;
    tex.generate_mipmaps_ = !vulchovy::render::is_compressed_texture_format(format) && mip_count == 1u;
    tex.pixels_.resize(expected_bytes);
    std::memcpy(tex.pixels_.data(), data.data() + payload_offset, expected_bytes);

    if (swizzle_bgra || fill_alpha_opaque) {
        for (std::size_t i = 0; i + 3 < tex.pixels_.size(); i += 4) {
            if (swizzle_bgra) {
                std::swap(tex.pixels_[i + 0], tex.pixels_[i + 2]);
            }
            if (fill_alpha_opaque) {
                tex.pixels_[i + 3] = 255u;
            }
        }
    }

    return tex;
}

vulchovy::render::TextureData load_dds_from_file(
    const std::filesystem::path& path,
    bool srgb,
    vulchovy::render::TextureWrap wrap_u,
    vulchovy::render::TextureWrap wrap_v,
    vulchovy::render::TextureFilter min_f,
    vulchovy::render::TextureFilter mag_f) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input) {
        throw std::runtime_error("Could not open DDS file: " + path.string());
    }
    const auto size = input.tellg();
    if (size <= 0) {
        throw std::runtime_error("Empty DDS file: " + path.string());
    }
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    input.seekg(0, std::ios::beg);
    input.read(reinterpret_cast<char*>(bytes.data()), size);
    if (!input) {
        throw std::runtime_error("Could not read DDS file: " + path.string());
    }
    return load_dds_from_memory(bytes, srgb, wrap_u, wrap_v, min_f, mag_f);
}

} // namespace apps::asset_import
