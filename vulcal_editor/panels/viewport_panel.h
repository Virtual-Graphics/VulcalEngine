#pragma once

#include "vulcal_editor/editor_camera.h"
#include "render/render_target.h"
#include "render/renderer.h"
#include "scene/scene_extractor.h"

#include <optional>

struct SDL_Window;

namespace apps {
class ImGuiRenderer;
}

namespace editor {

class EditorContext;
class UIActions;
class PluginRegistration;

enum class GizmoOperation { None, Translate, Rotate, Scale };
enum class GizmoMode { Local, World };

class ViewportPanel {
public:
    // Reset per-frame submission even if the window is closed, covered or unregistered.
    void begin_frame();
    void draw_contents(vulchovy::rhi::Device& device, apps::ImGuiRenderer& renderer, const EditorContext& ctx,
                       UIActions& actions);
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

    GizmoOperation gizmo_operation() const { return gizmo_op_; }
    void set_gizmo_operation(GizmoOperation op) { gizmo_op_ = op; }
    GizmoMode gizmo_mode() const { return gizmo_mode_; }
    void set_gizmo_mode(GizmoMode mode) { gizmo_mode_ = mode; }

private:
    std::optional<vulchovy::render::RenderTarget> target_;
    EditorCamera camera_;
    SDL_Window* captured_window_ = nullptr;
    float saved_mouse_x_         = 0.0f;
    float saved_mouse_y_         = 0.0f;
    bool visible_                = false;
    bool focused_                = false;
    bool camera_requested_       = false;
    bool gizmo_cancelled_        = false;
    GizmoOperation gizmo_op_     = GizmoOperation::Translate;
    GizmoMode gizmo_mode_        = GizmoMode::Local;
    std::optional<vulchovy::render::PickRequest> pending_pick_;
};

struct ViewportPlugin {
    static constexpr auto id = "vulcal.viewport";
    vulchovy::rhi::Device& device_;
    apps::ImGuiRenderer& renderer_;
    vulcal::scene::SceneExtractor extractor_{};
    ViewportPanel viewport_;
    bool show_debug_lines_ = true;
    bool read_pick_ = false;

    ~ViewportPlugin() { viewport_.release_resources(); }
    void register_editor(PluginRegistration& registration);
};

} // namespace editor
