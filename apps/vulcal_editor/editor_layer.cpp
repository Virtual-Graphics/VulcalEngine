#include "vulcal_editor/editor_layer.h"

#include "base/profiler.h"

#include "asset/gpu_resource_registry.h"
#include "base/logger.h"
#include "base/path_utils.h"
#include "common/imgui/imgui_integration.h"
#include "vulcal_editor/core/editor_context.h"
#include "vulcal_editor/panels/hierarchy_panel.h"
#include "vulcal_editor/panels/inspector_panel.h"
#include "vulcal_editor/plugins/builtin_plugins.h"
#include "vulcal_editor/plugins/command_search.h"
#include "vulcal_editor/plugins/console_plugin.h"
#include "vulcal_editor/plugins/entity_plugin.h"
#include "vulcal_editor/plugins/preferences_plugin.h"
#include "vulcal_editor/plugins/workspace_plugin.h"
#include "vulcal_editor/panels/viewport_panel.h"
#include "vulcal_editor/ui/editor_style.h"
#include "vulcal_editor/ui/operator_ui.h"
#include "engine/application.h"
#include "render/debug_draw.h"
#include "render/renderer.h"

#include <IconsLucide.h>
#include <imgui.h>
#include <utility>

namespace editor {

extern const unsigned char kRobotoFontData[];
extern const std::size_t kRobotoFontDataSize;
extern const unsigned char kLucideFontData[];
extern const std::size_t kLucideFontDataSize;

EditorLayer::EditorLayer()
        : engine::Layer("EditorLayer") {}

EditorLayer::EditorLayer(std::filesystem::path settings_directory) : EditorLayer() {
    settings_directory_ = std::move(settings_directory);
}

EditorLayer::~EditorLayer() { stop(); }

void EditorLayer::play() { session_.begin_play(); }

void EditorLayer::stop() { session_.end_play(); }

void EditorLayer::on_attach() {
    base_window_title_ = application().get_window().title();
    imgui_   = std::make_unique<apps::ImGuiIntegration>(
        application().get_window(),
        application().get_graphics_device(),
        application().get_graphics_api(),
        [] {
            ImGuiIO& io = ImGui::GetIO();
            // A Lucide icon should occupy one square text cell at every font size.
            constexpr float font_size = 15.0f;

            ImFontConfig text_cfg;
            text_cfg.FontDataOwnedByAtlas = false;
            text_cfg.OversampleH          = 2;
            text_cfg.OversampleV          = 2;
            io.Fonts->AddFontFromMemoryTTF(
                const_cast<unsigned char*>(kRobotoFontData),
                static_cast<int>(kRobotoFontDataSize),
                font_size, &text_cfg);

            ImFontConfig icon_cfg;
            icon_cfg.MergeMode            = true;
            icon_cfg.PixelSnapH           = true;
            icon_cfg.GlyphOffset.y        = 3.0f;
            icon_cfg.FontDataOwnedByAtlas = false;
            icon_cfg.OversampleH          = 2;
            icon_cfg.OversampleV          = 2;
            static constexpr ImWchar icon_ranges[] = { ICON_MIN_LC, ICON_MAX_16_LC, 0 };
            io.Fonts->AddFontFromMemoryTTF(
                const_cast<unsigned char*>(kLucideFontData),
                static_cast<int>(kLucideFontDataSize),
                font_size, &icon_cfg, icon_ranges);
        });
    ui::apply_editor_style();
    auto& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    io.IniFilename                       = nullptr;
    io.IniSavingRate                     = 0.1f; // Signal changes; Workspace owns the debounce and file writes.
    io.ConfigWindowsMoveFromTitleBarOnly = true;

    renderer_                            = std::make_unique<vulchovy::render::Renderer>(application().get_graphics_device());
    gpu_resources_                       = std::make_unique<vulcal::asset::GPUResourceRegistry>(assets_, *renderer_);

    std::filesystem::path root;
    try {
        root = settings_directory_ ? *settings_directory_ : settings::user_directory();
        registry_.preferences().initialize(root);
    } catch (const std::exception& error) {
        registry_.interaction().report_error(std::string("Preferences are in memory only. Cannot load settings: ") + error.what());
    }
    registry_.add_plugin<ProjectPlugin>(assets_, *gpu_resources_);
    registry_.add_plugin<BuildPlugin>();
    registry_.add_plugin<HistoryPlugin>();
    registry_.add_plugin<CommandSearchPlugin>();
    registry_.add_plugin<ScenePlugin>();
    registry_.add_plugin<HierarchyPlugin>();
    registry_.add_plugin<InspectorPlugin>();
    registry_.add_plugin<ViewportPlugin>(application().get_graphics_device(), imgui_->renderer(),
                                         vulcal::scene::SceneExtractor(*gpu_resources_));
    registry_.add_plugin<ConsolePlugin>();
    registry_.add_plugin<ViewPlugin>(registry_.workspace());
    registry_.add_plugin<EntityPlugin>();
    registry_.add_plugin<AssetPlugin>(assets_, *gpu_resources_);
    registry_.add_plugin<ComponentDrawers>();
    registry_.add_plugin<WorkspacePlugin>();
    registry_.add_plugin<PreferencesPlugin>(registry_.preferences());
    try {
        registry_.workspace().initialize(root, settings_directory_ ? "" : "vulcal_editor.ini");
    } catch (const std::exception& error) {
        registry_.interaction().report_error(std::string("Workspaces are in memory only. Cannot load settings: ") + error.what());
    }
    session_.document().new_scene();
    const auto entity_count = session_.scene().registry().view<vulcal::scene::TagComponent>().size();
    base::log::info("[editor] Editor initialized with {} entities", entity_count);
}

void EditorLayer::on_detach() {
    stop();
    if (!imgui_) return;
    try {
        registry_.workspace().update(0);
    } catch (const std::exception& e) {
        base::log::error("[workspace] Could not apply the last request: {}", e.what());
    }
    try {
        registry_.workspace().flush();
    } catch (const std::exception& e) {
        base::log::error("[workspace] Could not save on exit: {}", e.what());
    }
    try {
        registry_.preferences().flush();
    } catch (const std::exception& e) {
        base::log::error("[preferences] Could not save on exit: {}", e.what());
    }
    registry_.clear();
    imgui_.reset();
    gpu_resources_.reset();
    assets_.clear();
    renderer_.reset();
    application().get_window().set_title(base_window_title_);
}

void EditorLayer::on_update(base::Timestep dt) {
    VULCAL_PROFILE_SCOPE();
    registry_.preferences().update(dt.get_seconds());
    registry_.interaction().run_guarded([&] { registry_.workspace().update(dt.get_seconds()); });
    session_.update_play(dt.get_seconds());
    imgui_->begin_frame();
    registry_.begin_frame();
    registry_.workspace().draw();
    session_.document().end_edit_frame();
    registry_.draw_dialogs();
    const bool captured = registry_.update_input(dt.get_seconds(), application().get_window().handle());
    if (const auto id = pressed_shortcut(registry_, captured); !id.empty()) {
        registry_.interaction().run_guarded([&] { registry_.invoke(id, registry_.context()); });
    }
    imgui_->end_frame();
    update_window_title();
}

void EditorLayer::update_window_title() {
    auto title = base_window_title_;
    if (session_.has_scene()) {
        title += " - ";
        title += base::path_to_utf8(session_.document().suggested_scene_name());
        if (session_.document().scene_dirty()) title += " *";
    }
    application().get_window().set_title(std::move(title));
}

void EditorLayer::on_render() {
    VULCAL_PROFILE_SCOPE();
    const auto& window = application().get_window();
    if (window.width() == 0 || window.height() == 0) return;

    // Pass callbacks may still borrow plugin state after graph construction.
    EditorRegistry::DispatchScope guard(registry_.dispatch_depth_);
    const vulchovy::render::DebugDrawData debug{ vulchovy::render::DebugDraw::take_lines() };
    renderer_->begin_frame();
    try {
        renderer_->execute_graph([&](vulchovy::render::fg::FrameGraph& graph, vulchovy::render::fg::Blackboard& bb) {
            std::vector<vulchovy::render::fg::ImageHandle> sampled;
            EditorRenderFrame frame{ *renderer_, graph, bb, debug, sampled };
            registry_.render(frame);
            const auto backbuffer = graph.import_backbuffer("Window", window.width(), window.height());
            imgui_->add_to_graph(graph, backbuffer.color, sampled);
        });
    } catch (...) {
        renderer_->abort_frame();
        throw;
    }
    renderer_->end_frame();
    registry_.after_render(*renderer_);
}

} // namespace editor
