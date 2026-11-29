#include "common/imgui/imgui_render_target.h"

#include "rhi/opengl/interop.h"

#include <imgui.h>
#include <stdexcept>

namespace apps {

void draw_render_target(const vulchovy::rhi::RenderTarget& target, const ImVec2& size) {
    const auto texture_name = vulchovy::rhi::opengl::color_texture_name(target);
    if (!texture_name) throw std::invalid_argument("ImGui image requires a render target color attachment");
    // OpenGL3's ImGui backend consumes texture names, with vertically flipped framebuffer UVs.
    const ImTextureRef texture{ static_cast<ImTextureID>(texture_name) };
    ImGui::Image(texture, size, ImVec2{ 0.0f, 1.0f }, ImVec2{ 1.0f, 0.0f });
}

} // namespace apps
