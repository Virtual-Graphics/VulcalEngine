#pragma once

#include "asset/res/font_asset.h"

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>
#include <string_view>
#include <vector>

namespace vulcal::scene {

enum class TextHAlign : std::uint8_t { Left = 0, Center = 1, Right = 2 };
enum class TextVAlign : std::uint8_t { Top = 0, Middle = 1, Bottom = 2 };

struct TextQuad {
    // Local 2D coordinates in Y-up space (for 3D/world) or Y-down space (for UI),
    // depending on TextLayoutOptions::y_up.
    // min = (x0, y0), max = (x1, y1)
    glm::vec4 rect_{ 0.0f };
    glm::vec4 uv_rect_{ 0.0f };
};

struct TextLayoutOptions {
    float      font_size_ = 24.0f;
    TextHAlign h_align_   = TextHAlign::Left;
    TextVAlign v_align_   = TextVAlign::Top;
    bool       y_up_      = false; // false = screen-space UI (Y-down), true = 3D world-space (Y-up)
};

class TextLayout {
public:
    static std::vector<TextQuad> layout(const asset::FontData& font, std::string_view utf8_text,
                                        const TextLayoutOptions& options = {});
};

} // namespace vulcal::scene
