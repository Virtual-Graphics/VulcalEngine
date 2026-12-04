#pragma once

#include "vulcal_editor/editor_camera.h"
#include "rhi/device.h"

#include <memory>

struct SDL_Window;

namespace apps {
class ImGuiRenderer;
}

namespace editor {

class ViewportPanel {
public:
    void draw(bool& open, vulchovy::rhi::Device& device, apps::ImGuiRenderer& renderer);
    void update_camera(float seconds, SDL_Window* window);
    void release_camera();
    // Call before destroying the window, ImGui or graphics context.
    void release_resources();
    float aspect() const;
    vulchovy::render::CameraData camera_data() const;
    bool visible() const { return visible_; }
    bool controlling_camera() const { return captured_window_ != nullptr; }
    vulchovy::rhi::RenderTarget& target() { return *target_; }

private:
    std::unique_ptr<vulchovy::rhi::RenderTarget> target_;
    EditorCamera camera_;
    SDL_Window* captured_window_ = nullptr;
    float saved_mouse_x_         = 0.0f;
    float saved_mouse_y_         = 0.0f;
    bool visible_                = false;
    bool focused_                = false;
    bool camera_requested_       = false;
};

} // namespace editor
