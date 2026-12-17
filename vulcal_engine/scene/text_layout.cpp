#include "scene/text_layout.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace vulcal::scene {
namespace {

std::uint32_t decode_utf8(std::string_view text, std::size_t& pos) noexcept {
    const auto b0 = static_cast<std::uint8_t>(text[pos++]);
    if (b0 < 0x80u) return b0;

    auto read_cont = [&](std::uint32_t& out) -> bool {
        if (pos >= text.size()) return false;
        const auto c = static_cast<std::uint8_t>(text[pos]);
        if ((c & 0xC0u) != 0x80u) return false;
        ++pos;
        out = (out << 6u) | (c & 0x3Fu);
        return true;
    };

    if ((b0 & 0xE0u) == 0xC0u) {
        std::uint32_t cp = b0 & 0x1Fu;
        return read_cont(cp) ? cp : 0xFFFDu;
    }
    if ((b0 & 0xF0u) == 0xE0u) {
        std::uint32_t cp = b0 & 0x0Fu;
        return (read_cont(cp) && read_cont(cp)) ? cp : 0xFFFDu;
    }
    if ((b0 & 0xF8u) == 0xF0u) {
        std::uint32_t cp = b0 & 0x07u;
        return (read_cont(cp) && read_cont(cp) && read_cont(cp)) ? cp : 0xFFFDu;
    }
    return 0xFFFDu;
}

} // namespace

std::vector<TextQuad> TextLayout::layout(const asset::FontData& font, std::string_view utf8_text,
                                         const TextLayoutOptions& options) {
    std::vector<TextQuad> quads;
    if (utf8_text.empty() || options.font_size_ <= 0.0f) return quads;

    const float scale       = options.font_size_;
    const float line_height = font.line_height_ * scale;
    const float ascender    = font.ascender_ * scale;

    struct LineRun {
        std::vector<std::uint32_t> codepoints;
        float width = 0.0f;
    };

    std::vector<LineRun> lines;
    lines.emplace_back();

    std::size_t pos = 0;
    while (pos < utf8_text.size()) {
        const std::uint32_t cp = decode_utf8(utf8_text, pos);
        if (cp == '\r') continue;
        if (cp == '\n') {
            lines.emplace_back();
            continue;
        }
        auto& line = lines.back();
        line.codepoints.push_back(cp);
        if (const auto* g = font.find_glyph(cp)) {
            line.width += g->advance_ * scale;
        }
    }

    const float total_height = static_cast<float>(lines.size()) * line_height;
    float block_top = 0.0f;
    if (options.y_up_) {
        switch (options.v_align_) {
            case TextVAlign::Top:    block_top = 0.0f; break;
            case TextVAlign::Middle: block_top = total_height * 0.5f; break;
            case TextVAlign::Bottom: block_top = total_height; break;
        }
    } else {
        switch (options.v_align_) {
            case TextVAlign::Top:    block_top = 0.0f; break;
            case TextVAlign::Middle: block_top = -total_height * 0.5f; break;
            case TextVAlign::Bottom: block_top = -total_height; break;
        }
    }

    for (std::size_t line_idx = 0; line_idx < lines.size(); ++line_idx) {
        const auto& line = lines[line_idx];
        float pen_x = 0.0f;
        switch (options.h_align_) {
            case TextHAlign::Left:   pen_x = 0.0f; break;
            case TextHAlign::Center: pen_x = -line.width * 0.5f; break;
            case TextHAlign::Right:  pen_x = -line.width; break;
        }

        const float baseline_y = options.y_up_
            ? (block_top - ascender - static_cast<float>(line_idx) * line_height)
            : (block_top + ascender + static_cast<float>(line_idx) * line_height);

        for (const std::uint32_t cp : line.codepoints) {
            const auto* g = font.find_glyph(cp);
            if (!g) continue;

            const float w = (g->plane_bounds_.z - g->plane_bounds_.x) * scale;
            const float h = (g->plane_bounds_.w - g->plane_bounds_.y) * scale;
            if (w > 0.0f && h > 0.0f) {
                const float x0 = pen_x + g->plane_bounds_.x * scale;
                const float x1 = pen_x + g->plane_bounds_.z * scale;
                if (options.y_up_) {
                    // plane_bounds_ is already Y-up (y=bottom, w=top).
                    const float y0 = baseline_y + g->plane_bounds_.y * scale;
                    const float y1 = baseline_y + g->plane_bounds_.w * scale;
                    // In Y-up quad rendering (SpritePass), v0 maps to bottom (y0) and v1 maps to top (y1),
                    // while atlas_bounds_ has v0=top, v1=bottom.
                    quads.push_back(TextQuad{
                        .rect_    = { x0, y0, x1, y1 },
                        .uv_rect_ = { g->atlas_bounds_.x, g->atlas_bounds_.w, g->atlas_bounds_.z, g->atlas_bounds_.y },
                    });
                } else {
                    // Y-down screen-space UI: top = baseline_y - plane_top, bottom = baseline_y - plane_bottom.
                    const float y0 = baseline_y - g->plane_bounds_.w * scale;
                    const float y1 = baseline_y - g->plane_bounds_.y * scale;
                    quads.push_back(TextQuad{
                        .rect_    = { x0, y0, x1, y1 },
                        .uv_rect_ = g->atlas_bounds_,
                    });
                }
            }
            pen_x += g->advance_ * scale;
        }
    }

    return quads;
}

} // namespace vulcal::scene
