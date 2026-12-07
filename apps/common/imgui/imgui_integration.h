#pragma once

#include "render/frame_graph/frame_graph.h"
#include "rhi/rendering_info.h"
#include "rhi/rhi_init.h"

#include <functional>
#include <glm/vec4.hpp>
#include <memory>
#include <span>

struct ImGuiContext;

namespace base {
class Window;
}

namespace vulchovy::rhi {
class Device;
}

namespace apps {

class ImGuiRenderer;

// Owns one application's ImGui context and its pure-RHI + SDL3 backend integration.
// The window and graphics device must outlive this object.
// Owns the window's single event callback until destruction.
class ImGuiIntegration {
public:
    ImGuiIntegration(base::Window& window, vulchovy::rhi::Device& device, vulchovy::rhi::GraphicsAPI api,
                     std::function<void()> configure_fonts = {});
    ~ImGuiIntegration();

    ImGuiIntegration(const ImGuiIntegration&)            = delete;
    ImGuiIntegration& operator=(const ImGuiIntegration&) = delete;

    void begin_frame();
    // Ends the UI frame and finalizes draw data for add_to_graph().
    void end_frame();
    // Registers the ImGui overlay pass into graph targeting target_color.
    void add_to_graph(vulchovy::render::fg::FrameGraph& graph,
                      vulchovy::render::fg::ImageHandle target_color,
                      std::span<const vulchovy::render::fg::ImageHandle> sampled_inputs = {},
                      vulchovy::rhi::LoadOp load_op = vulchovy::rhi::LoadOp::Clear,
                      const glm::vec4& clear_color = { 0.08f, 0.08f, 0.08f, 1.0f });

    bool wants_mouse() const;
    bool wants_keyboard() const;

    ImGuiRenderer& renderer() { return *renderer_; }

private:
    void shutdown();

    base::Window&                  window_;
    ImGuiContext*                  context_ = nullptr;
    std::unique_ptr<ImGuiRenderer> renderer_;
};

} // namespace apps
