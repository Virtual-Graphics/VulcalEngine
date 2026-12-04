#pragma once

struct ImVec2;
namespace vulchovy::rhi {
class RenderTarget;
}

namespace apps {

class ImGuiRenderer;

// Draw the current color attachment using the renderer's texture convention.
// The target must retain its attachments until ImGuiIntegration::render() completes.
void draw_render_target(const vulchovy::rhi::RenderTarget& target, const ImVec2& size, ImGuiRenderer& renderer);

} // namespace apps
