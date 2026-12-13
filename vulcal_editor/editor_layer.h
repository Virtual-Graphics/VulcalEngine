#pragma once

#include "asset/asset_manager.h"
#include "vulcal_editor/core/editor_session.h"
#include "vulcal_editor/core/editor_registry.h"
#include "vulcal_editor/panels/viewport_panel.h"
#include "engine/layer.h"
#include "scene/scene_extractor.h"

#include <memory>
#include <string>

namespace apps {
class ImGuiIntegration;
}
namespace vulchovy::render {
class Renderer;
}
namespace vulcal::asset {
class GPUResourceRegistry;
}

namespace editor {

class BuildSettingsDialog;
class EditorActions;
class ErrorDialog;
class NewProjectDialog;

// Assembles editor services and panels, manages their lifetime and frame order.
class EditorLayer : public engine::Layer {
public:
    EditorLayer();
    ~EditorLayer() override;

    void on_attach() override;
    void on_detach() override;
    void on_update(base::Timestep dt) override;
    void on_render() override;

    EditorSession& session() { return session_; }
    const EditorSession& session() const { return session_; }
    EditorRegistry& registry() { return registry_; }
    EditorActions& actions();
    void play();
    void stop();

private:
    void update_window_title();

    vulcal::asset::AssetManager assets_;

    std::unique_ptr<vulchovy::render::Renderer> renderer_;
    std::unique_ptr<vulcal::asset::GPUResourceRegistry> gpu_resources_;
    std::unique_ptr<vulcal::scene::SceneExtractor> extractor_;

    EditorSession session_;
    std::unique_ptr<EditorActions> actions_;
    std::unique_ptr<NewProjectDialog> new_project_dialog_;
    std::unique_ptr<BuildSettingsDialog> build_settings_dialog_;
    std::unique_ptr<ErrorDialog> error_dialog_;

    ViewportPanel viewport_;

    std::string base_window_title_;
    bool show_debug_lines_ = true;
    EditorRegistry registry_{ session_ };
    // The workspace settings handler must outlive the ImGui context.
    std::unique_ptr<apps::ImGuiIntegration> imgui_;
};

} // namespace editor
