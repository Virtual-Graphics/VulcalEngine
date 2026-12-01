#pragma once

struct ImGuiContext;

namespace base {
class Window;
}

namespace vulchovy::rhi {
class Device;
}

namespace apps {

// Owns one application's ImGui context and its SDL3/OpenGL backends.
// The window and its current OpenGL context must outlive this object.
// Owns the window's single event callback until destruction.
class ImGuiIntegration {
public:
    ImGuiIntegration(base::Window& window, vulchovy::rhi::Device& device);
    ~ImGuiIntegration();

    ImGuiIntegration(const ImGuiIntegration&) = delete;
    ImGuiIntegration& operator=(const ImGuiIntegration&) = delete;

    void begin_frame();
    // Ends the UI frame and finalizes draw data for render().
    void end_frame();
    // Submits the finalized UI as an overlay to the window's default framebuffer.
    void render();

    bool wants_mouse() const;
    bool wants_keyboard() const;

private:
    void shutdown();

    base::Window& window_;
    vulchovy::rhi::Device& device_;
    ImGuiContext* context_ = nullptr;
    bool sdl_initialized_ = false;
    bool opengl_initialized_ = false;
};

} // namespace apps
