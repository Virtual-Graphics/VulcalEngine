#pragma once

#include "render/resources/texture_data.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <glm/vec4.hpp>
#include <span>
#include <unordered_map>

namespace vulcal::asset {

enum class FontAtlasMode : std::uint8_t {
    BitmapRGBA = 0,
    MSDF       = 1,
};

struct GlyphMetrics {
    std::uint32_t codepoint_ = 0;
    float         advance_   = 0.0f;            // horizontal advance in em units (1.0 = 1 font_size)
    glm::vec4     plane_bounds_{ 0.0f };        // left, bottom, right, top relative to baseline in em units (Y-up)
    glm::vec4     atlas_bounds_{ 0.0f };        // u0, v0, u1, v1 in [0, 1] texture coordinates
};

struct FontData {
    FontAtlasMode mode_        = FontAtlasMode::BitmapRGBA;
    float         px_range_    = 4.0f;          // distance field pixel range (used by MSDF)
    float         line_height_ = 1.2f;          // line height in em units
    float         ascender_    = 0.8f;          // ascender above baseline in em units
    float         descender_   = -0.2f;         // descender below baseline in em units (typically negative)
    vulchovy::render::TextureData atlas_texture_;
    std::unordered_map<std::uint32_t, GlyphMetrics> glyphs_;

    const GlyphMetrics* find_glyph(std::uint32_t codepoint) const noexcept {
        if (const auto it = glyphs_.find(codepoint); it != glyphs_.end()) {
            return &it->second;
        }
        if (const auto fallback = glyphs_.find(static_cast<std::uint32_t>('?')); fallback != glyphs_.end()) {
            return &fallback->second;
        }
        return nullptr;
    }
};

class FontAsset {
public:
    static FontData read(const std::filesystem::path& path);
    static FontData read(std::span<const std::byte> data);
    static void write(const std::filesystem::path& path, const FontData& font);

    // Bakes a TTF/OTF font into an RGBA8_UNORM bitmap atlas with mipmaps enabled.
    static FontData bake_from_ttf(std::span<const std::byte> ttf_bytes, float pixel_height = 64.0f,
                                  std::span<const std::uint32_t> extra_codepoints = {});
    static FontData bake_from_ttf_file(const std::filesystem::path& path, float pixel_height = 64.0f,
                                       std::span<const std::uint32_t> extra_codepoints = {});
};

} // namespace vulcal::asset
