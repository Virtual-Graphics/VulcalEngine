#pragma once

#include "asset/asset_manager.h"
#include "asset/asset_registry.h"
#include "audio/audio_engine.h"
#include "engine/layer.h"
#include "engine/world_runtime.h"
#include "vulcal_editor/editor_context.h"
#include "vulcal_editor/panels/asset_browser_panel.h"
#include "vulcal_editor/panels/debug_panel.h"
#include "vulcal_editor/panels/hierarchy_panel.h"
#include "vulcal_editor/panels/inspector_panel.h"
#include "vulcal_editor/panels/viewport_panel.h"
#include "scene/scene_debug_draw.h"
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

    EditorContext& context() { return context_; }
    const EditorContext& context() const { return context_; }
    EditorActions& actions();
    PropertyEditor& property_editor() { return inspector_.properties(); }
    void play();
    void stop();

private:
    void draw_workspace();
    void draw_file_menu();
    void update_window_title();

    void handle_shortcuts();

    std::unique_ptr<apps::ImGuiIntegration> imgui_;

    vulcal::asset::AssetManager assets_;
    vulcal::asset::AssetRegistry asset_registry_;

    std::unique_ptr<vulchovy::render::Renderer> renderer_;
    std::unique_ptr<vulcal::asset::GPUResourceRegistry> gpu_resources_;
    std::unique_ptr<vulcal::scene::SceneExtractor> extractor_;
    std::unique_ptr<vulcal::audio::AudioEngine> audio_engine_;

    EditorContext context_;
    // Declared after context so runtime scripts always die before their scene.
    vulcal::engine::WorldRuntime world_runtime_{ context_.schema() };
    std::unique_ptr<EditorActions> actions_;
    std::unique_ptr<NewProjectDialog> new_project_dialog_;
    std::unique_ptr<BuildSettingsDialog> build_settings_dialog_;
    std::unique_ptr<ErrorDialog> error_dialog_;

    HierarchyPanel hierarchy_;
    InspectorPanel inspector_;
    ViewportPanel viewport_;
    AssetBrowserPanel asset_browser_;
    DebugPanel debug_panel_;

    std::string base_window_title_;
    bool hierarchy_open_        = true;
    bool inspector_open_        = true;
    bool viewport_open_         = true;
    bool asset_browser_open_    = true;
    bool debug_open_            = true;
    bool show_grid_             = true;
    bool show_debug_lines_      = false;
    vulcal::scene::SceneDebugDrawOptions debug_draw_options_;
    bool reset_layout_          = false;
};

} // namespace editor
