#pragma once

#include "rhi/rhi_init.h"

#include <memory>

struct ImGuiContext;

namespace base {
class Window;
}

namespace vulchovy::rhi {
class Device;
}

namespace apps {

class ImGuiRenderer;

// Owns one application's ImGui context and its backend integration.
// The window and graphics device must outlive this object.
// Owns the window's single event callback until destruction.
class ImGuiIntegration {
public:
    ImGuiIntegration(base::Window& window, vulchovy::rhi::Device& device, vulchovy::rhi::GraphicsAPI api);
    ~ImGuiIntegration();

    ImGuiIntegration(const ImGuiIntegration&) = delete;
    ImGuiIntegration& operator=(const ImGuiIntegration&) = delete;

    void begin_frame();
    // Ends the UI frame and finalizes draw data for render().
    void end_frame();
    // Submits the finalized UI as an overlay to the window backbuffer.
    void render();

    bool wants_mouse() const;
    bool wants_keyboard() const;

    ImGuiRenderer& renderer() { return *renderer_; }

private:
    void shutdown();

    base::Window& window_;
    ImGuiContext* context_ = nullptr;
    std::unique_ptr<ImGuiRenderer> renderer_;
};

} // namespace apps
