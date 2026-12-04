#include "common/imgui/imgui_render_target.h"

#include "common/imgui/imgui_renderer.h"
#include "rhi/render_target.h"

#include <imgui.h>
#include <stdexcept>

namespace apps {

void draw_render_target(const vulchovy::rhi::RenderTarget& target, const ImVec2& size, ImGuiRenderer& renderer) {
    const auto view = target.color_view();
    if (!view) {
        throw std::invalid_argument("ImGui image requires a render target color attachment");
    }

    const ImTextureRef texture = renderer.texture_ref(*view);
    const bool bottom_left     = renderer.texture_origin_bottom_left();
    const ImVec2 uv0           = bottom_left ? ImVec2{ 0.0f, 1.0f } : ImVec2{ 0.0f, 0.0f };
    const ImVec2 uv1           = bottom_left ? ImVec2{ 1.0f, 0.0f } : ImVec2{ 1.0f, 1.0f };
    ImGui::Image(texture, size, uv0, uv1);
}

} // namespace apps
