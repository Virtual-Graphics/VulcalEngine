#pragma once

#include "vulcal_editor/editor_camera.h"
#include "render/render_target.h"
#include "render/renderer.h"

#include <optional>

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
    const vulchovy::render::RenderAttachments& attachments() const { return target_.value().attachments(); }
    std::shared_ptr<vulchovy::rhi::ImageView> color_view() const { return target_ ? target_->sampled_color_view() : nullptr; }
    std::optional<vulchovy::render::PickRequest> take_pick_request();

private:
    std::optional<vulchovy::render::RenderTarget> target_;
    EditorCamera camera_;
    SDL_Window* captured_window_ = nullptr;
    float saved_mouse_x_         = 0.0f;
    float saved_mouse_y_         = 0.0f;
    bool visible_                = false;
    bool focused_                = false;
    bool camera_requested_       = false;
    std::optional<vulchovy::render::PickRequest> pending_pick_;
};

} // namespace editor
