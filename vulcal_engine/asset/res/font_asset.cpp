#include "asset/res/font_asset.h"

#include "base/binary_io.h"
#include "base/logger.h"
#include "base/path_utils.h"
#include "resource/directory_provider.h"
#include "stb_truetype.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace vulcal::asset {
namespace {

constexpr std::array<char, 8> kMagic{ 'V', 'U', 'L', 'F', 'O', 'N', 'T', '1' };
constexpr std::uint32_t       kVersion = 1;

bool parse_mode(std::uint8_t raw, FontAtlasMode& out) noexcept {
    switch (static_cast<FontAtlasMode>(raw)) {
        case FontAtlasMode::BitmapRGBA:
        case FontAtlasMode::MSDF:
            out = static_cast<FontAtlasMode>(raw);
            return true;
        default:
            return false;
    }
}

void write_u8(std::ostream& out, std::uint8_t value) {
    out.write(reinterpret_cast<const char*>(&value), 1);
    if (!out) throw std::runtime_error("Failed to write u8 to font stream");
}

std::uint8_t read_u8(std::istream& in) {
    std::uint8_t value = 0;
    in.read(reinterpret_cast<char*>(&value), 1);
    if (!in) throw std::runtime_error("Failed to read u8 from font stream");
    return value;
}

void write_bytes(std::ostream& out, std::span<const std::byte> bytes) {
    if (!bytes.empty()) {
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        if (!out) throw std::runtime_error("Failed to write bytes to font stream");
    }
}

void read_bytes(std::istream& in, std::span<std::byte> bytes) {
    if (!bytes.empty()) {
        in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        if (!in) throw std::runtime_error("Failed to read bytes from font stream");
    }
}

void write_vec4_le(std::ostream& out, const glm::vec4& v) {
    base::binary::write_float_le(out, v.x);
    base::binary::write_float_le(out, v.y);
    base::binary::write_float_le(out, v.z);
    base::binary::write_float_le(out, v.w);
}

glm::vec4 read_vec4_le(std::istream& in) {
    glm::vec4 v{};
    v.x = base::binary::read_float_le(in);
    v.y = base::binary::read_float_le(in);
    v.z = base::binary::read_float_le(in);
    v.w = base::binary::read_float_le(in);
    return v;
}

} // namespace

FontData FontAsset::read(const std::filesystem::path& path) {
    base::log::debug("[asset][font] reading {}", path.string());
    const auto absolute = std::filesystem::absolute(path);
    const resource::DirectoryProvider resources(absolute.parent_path());
    return read(resources.read_binary(base::path_to_utf8(absolute.filename())));
}

FontData FontAsset::read(std::span<const std::byte> data) {
    const std::string bytes(reinterpret_cast<const char*>(data.data()), data.size());
    std::istringstream input(bytes, std::ios::binary);
    if (!input) {
        throw std::runtime_error("Failed to open font asset stream");
    }

    std::array<char, 8> magic{};
    read_bytes(input, std::as_writable_bytes(std::span{ magic }));
    if (magic != kMagic) {
        throw std::runtime_error("Invalid font asset magic header");
    }

    const std::uint32_t version = base::binary::read_u32_le(input);
    if (version != kVersion) {
        throw std::runtime_error("Unsupported font asset version");
    }

    FontData font;
    const std::uint8_t raw_mode = read_u8(input);
    if (!parse_mode(raw_mode, font.mode_)) {
        throw std::runtime_error("Unsupported font atlas mode");
    }
    font.px_range_    = base::binary::read_float_le(input);
    font.line_height_ = base::binary::read_float_le(input);
    font.ascender_    = base::binary::read_float_le(input);
    font.descender_   = base::binary::read_float_le(input);

    const std::uint32_t glyph_count = base::binary::read_u32_le(input);
    font.glyphs_.reserve(glyph_count);
    for (std::uint32_t i = 0; i < glyph_count; ++i) {
        GlyphMetrics g;
        g.codepoint_    = base::binary::read_u32_le(input);
        g.advance_      = base::binary::read_float_le(input);
        g.plane_bounds_ = read_vec4_le(input);
        g.atlas_bounds_ = read_vec4_le(input);
        font.glyphs_.emplace(g.codepoint_, g);
    }

    auto& tex = font.atlas_texture_;
    tex.width_            = base::binary::read_u32_le(input);
    tex.height_           = base::binary::read_u32_le(input);
    tex.mip_levels_       = 1;
    tex.format_           = static_cast<vulchovy::render::TextureFormat>(base::binary::read_u32_le(input));
    tex.wrap_u_           = vulchovy::render::TextureWrap::ClampToEdge;
    tex.wrap_v_           = vulchovy::render::TextureWrap::ClampToEdge;
    tex.min_filter_       = vulchovy::render::TextureFilter::Linear;
    tex.mag_filter_       = vulchovy::render::TextureFilter::Linear;
    tex.generate_mipmaps_ = true;

    const std::uint64_t pixel_size = base::binary::read_u64_le(input);
    tex.pixels_.resize(static_cast<std::size_t>(pixel_size));
    if (pixel_size > 0) {
        read_bytes(input, std::as_writable_bytes(std::span{ tex.pixels_ }));
    }
    return font;
}

void FontAsset::write(const std::filesystem::path& path, const FontData& font) {
    if (font.atlas_texture_.width_ == 0 || font.atlas_texture_.height_ == 0 || font.atlas_texture_.pixels_.empty()) {
        throw std::invalid_argument("Font atlas texture cannot be empty");
    }
    std::filesystem::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) {
        throw std::runtime_error("Failed to open font asset for writing: " + path.string());
    }

    write_bytes(output, std::as_bytes(std::span{ kMagic }));
    base::binary::write_u32_le(output, kVersion);
    write_u8(output, static_cast<std::uint8_t>(font.mode_));
    base::binary::write_float_le(output, font.px_range_);
    base::binary::write_float_le(output, font.line_height_);
    base::binary::write_float_le(output, font.ascender_);
    base::binary::write_float_le(output, font.descender_);

    base::binary::write_u32_le(output, static_cast<std::uint32_t>(font.glyphs_.size()));
    for (const auto& [cp, g] : font.glyphs_) {
        base::binary::write_u32_le(output, cp);
        base::binary::write_float_le(output, g.advance_);
        write_vec4_le(output, g.plane_bounds_);
        write_vec4_le(output, g.atlas_bounds_);
    }

    const auto& tex = font.atlas_texture_;
    base::binary::write_u32_le(output, tex.width_);
    base::binary::write_u32_le(output, tex.height_);
    base::binary::write_u32_le(output, static_cast<std::uint32_t>(tex.format_));
    base::binary::write_u64_le(output, static_cast<std::uint64_t>(tex.pixels_.size()));
    if (!tex.pixels_.empty()) {
        write_bytes(output, std::as_bytes(std::span{ tex.pixels_ }));
    }
}

FontData FontAsset::bake_from_ttf(std::span<const std::byte> ttf_bytes, float pixel_height,
                                  std::span<const std::uint32_t> extra_codepoints) {
    if (ttf_bytes.empty()) {
        throw std::invalid_argument("TTF font bytes cannot be empty");
    }
    if (pixel_height <= 0.0f) {
        throw std::invalid_argument("Font pixel height must be positive");
    }

    stbtt_fontinfo info{};
    const auto* font_ptr = reinterpret_cast<const unsigned char*>(ttf_bytes.data());
    if (!stbtt_InitFont(&info, font_ptr, stbtt_GetFontOffsetForIndex(font_ptr, 0))) {
        throw std::runtime_error("Failed to parse TTF/OTF font data");
    }

    const float scale = stbtt_ScaleForPixelHeight(&info, pixel_height);
    int raw_ascent = 0, raw_descent = 0, raw_line_gap = 0;
    stbtt_GetFontVMetrics(&info, &raw_ascent, &raw_descent, &raw_line_gap);

    FontData font;
    font.mode_        = FontAtlasMode::BitmapRGBA;
    font.px_range_    = 4.0f;
    font.ascender_    = static_cast<float>(raw_ascent) * scale / pixel_height;
    font.descender_   = static_cast<float>(raw_descent) * scale / pixel_height;
    font.line_height_ = static_cast<float>(raw_ascent - raw_descent + raw_line_gap) * scale / pixel_height;

    std::set<std::uint32_t> codepoints;
    for (std::uint32_t cp = 32; cp <= 126; ++cp) {
        codepoints.insert(cp);
    }
    for (const std::uint32_t cp : extra_codepoints) {
        codepoints.insert(cp);
    }

    struct RasterGlyph {
        std::uint32_t codepoint = 0;
        int w = 0, h = 0;
        int ix0 = 0, iy0 = 0, ix1 = 0, iy1 = 0;
        float advance = 0.0f;
        std::vector<unsigned char> bitmap;
    };

    std::vector<RasterGlyph> rasterized;
    rasterized.reserve(codepoints.size());

    for (const std::uint32_t cp : codepoints) {
        int advance_width = 0, lsb = 0;
        stbtt_GetCodepointHMetrics(&info, static_cast<int>(cp), &advance_width, &lsb);

        RasterGlyph rg;
        rg.codepoint = cp;
        rg.advance   = static_cast<float>(advance_width) * scale / pixel_height;
        stbtt_GetCodepointBitmapBox(&info, static_cast<int>(cp), scale, scale, &rg.ix0, &rg.iy0, &rg.ix1, &rg.iy1);
        rg.w = std::max(0, rg.ix1 - rg.ix0);
        rg.h = std::max(0, rg.iy1 - rg.iy0);

        if (rg.w > 0 && rg.h > 0) {
            rg.bitmap.resize(static_cast<std::size_t>(rg.w) * static_cast<std::size_t>(rg.h));
            stbtt_MakeCodepointBitmap(&info, rg.bitmap.data(), rg.w, rg.h, rg.w, scale, scale, static_cast<int>(cp));
        }
        rasterized.push_back(std::move(rg));
    }

    // Sort tallest first for tighter row packing.
    std::sort(rasterized.begin(), rasterized.end(), [](const RasterGlyph& a, const RasterGlyph& b) {
        return a.h > b.h;
    });

    constexpr std::uint32_t kPadding = 2;
    std::uint32_t atlas_dim = 512;
    bool packed = false;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> positions(rasterized.size());

    while (!packed && atlas_dim <= 4096) {
        std::uint32_t pen_x = kPadding;
        std::uint32_t pen_y = kPadding;
        std::uint32_t row_h = 0;
        packed = true;

        for (std::size_t i = 0; i < rasterized.size(); ++i) {
            const auto& rg = rasterized[i];
            if (rg.w == 0 || rg.h == 0) {
                positions[i] = { 0, 0 };
                continue;
            }
            const std::uint32_t gw = static_cast<std::uint32_t>(rg.w);
            const std::uint32_t gh = static_cast<std::uint32_t>(rg.h);
            if (pen_x + gw + kPadding > atlas_dim) {
                pen_x = kPadding;
                pen_y += row_h + kPadding;
                row_h = 0;
            }
            if (pen_y + gh + kPadding > atlas_dim) {
                packed = false;
                atlas_dim *= 2;
                break;
            }
            positions[i] = { pen_x, pen_y };
            pen_x += gw + kPadding;
            row_h = std::max(row_h, gh);
        }
    }

    if (!packed) {
        throw std::runtime_error("Font atlas exceeds maximum 4096x4096 dimensions");
    }

    auto& tex = font.atlas_texture_;
    tex.width_            = atlas_dim;
    tex.height_           = atlas_dim;
    tex.mip_levels_       = 1;
    tex.format_           = vulchovy::render::TextureFormat::RGBA8_UNORM;
    tex.wrap_u_           = vulchovy::render::TextureWrap::ClampToEdge;
    tex.wrap_v_           = vulchovy::render::TextureWrap::ClampToEdge;
    tex.min_filter_       = vulchovy::render::TextureFilter::Linear;
    tex.mag_filter_       = vulchovy::render::TextureFilter::Linear;
    tex.generate_mipmaps_ = true;
    tex.pixels_.assign(static_cast<std::size_t>(atlas_dim) * static_cast<std::size_t>(atlas_dim) * 4u, 0u);

    // Pre-fill RGB=255 so linear filtering / mipmapping interpolates white with varying alpha cleanly.
    for (std::size_t i = 0; i < tex.pixels_.size(); i += 4u) {
        tex.pixels_[i + 0u] = 255u;
        tex.pixels_[i + 1u] = 255u;
        tex.pixels_[i + 2u] = 255u;
    }

    const float inv_dim = 1.0f / static_cast<float>(atlas_dim);
    for (std::size_t i = 0; i < rasterized.size(); ++i) {
        const auto& rg = rasterized[i];
        const auto [px, py] = positions[i];

        for (int y = 0; y < rg.h; ++y) {
            for (int x = 0; x < rg.w; ++x) {
                const std::size_t dst_idx =
                    (static_cast<std::size_t>(py + static_cast<std::uint32_t>(y)) * atlas_dim +
                     static_cast<std::size_t>(px + static_cast<std::uint32_t>(x))) * 4u;
                tex.pixels_[dst_idx + 3u] = rg.bitmap[static_cast<std::size_t>(y) * rg.w + x];
            }
        }

        GlyphMetrics metrics;
        metrics.codepoint_ = rg.codepoint;
        metrics.advance_   = rg.advance;
        if (rg.w > 0 && rg.h > 0) {
            metrics.plane_bounds_ = {
                static_cast<float>(rg.ix0) / pixel_height,
                static_cast<float>(-rg.iy1) / pixel_height,
                static_cast<float>(rg.ix1) / pixel_height,
                static_cast<float>(-rg.iy0) / pixel_height,
            };
            metrics.atlas_bounds_ = {
                static_cast<float>(px) * inv_dim,
                static_cast<float>(py) * inv_dim,
                static_cast<float>(px + static_cast<std::uint32_t>(rg.w)) * inv_dim,
                static_cast<float>(py + static_cast<std::uint32_t>(rg.h)) * inv_dim,
            };
        }
        font.glyphs_.emplace(metrics.codepoint_, metrics);
    }

    return font;
}

FontData FontAsset::bake_from_ttf_file(const std::filesystem::path& path, float pixel_height,
                                       std::span<const std::uint32_t> extra_codepoints) {
    const auto absolute = std::filesystem::absolute(path);
    const resource::DirectoryProvider resources(absolute.parent_path());
    const auto bytes = resources.read_binary(base::path_to_utf8(absolute.filename()));
    return bake_from_ttf(bytes, pixel_height, extra_codepoints);
}

} // namespace vulcal::asset
