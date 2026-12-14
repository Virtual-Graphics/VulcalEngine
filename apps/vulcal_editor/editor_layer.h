#pragma once

#include "asset/asset_manager.h"
#include "vulcal_editor/core/editor_session.h"
#include "vulcal_editor/core/editor_registry.h"
#include "engine/layer.h"

#include <filesystem>
#include <memory>
#include <optional>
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

// Assembles editor services and panels, manages their lifetime and frame order.
class EditorLayer : public engine::Layer {
public:
    EditorLayer();
    explicit EditorLayer(std::filesystem::path settings_directory);
    ~EditorLayer() override;

    void on_attach() override;
    void on_detach() override;
    void on_update(base::Timestep dt) override;
    void on_render() override;

    EditorSession& session() { return session_; }
    const EditorSession& session() const { return session_; }
    EditorRegistry& registry() { return registry_; }
    void play();
    void stop();

private:
    void update_window_title();

    vulcal::asset::AssetManager assets_;

    std::unique_ptr<vulchovy::render::Renderer> renderer_;
    std::unique_ptr<vulcal::asset::GPUResourceRegistry> gpu_resources_;

    EditorSession session_;

    std::string base_window_title_;
    EditorRegistry registry_{ session_ };
    std::optional<std::filesystem::path> settings_directory_;
    std::unique_ptr<apps::ImGuiIntegration> imgui_;
};

} // namespace editor
