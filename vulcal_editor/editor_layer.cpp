#include "vulcal_editor/editor_layer.h"

#include "base/profiler.h"

#include "asset/gpu_resource_registry.h"
#include "base/logger.h"
#include "base/path_utils.h"
#include "common/imgui/imgui_integration.h"
#include "vulcal_editor/dialogs/build_settings_dialog.h"
#include "vulcal_editor/dialogs/error_dialog.h"
#include "vulcal_editor/dialogs/new_project_dialog.h"
#include "vulcal_editor/editor_actions.h"
#include "vulcal_editor/core/editor_context.h"
#include "vulcal_editor/plugins/entity_plugin.h"
#include "vulcal_editor/ui/editor_style.h"
#include "vulcal_editor/ui/operator_ui.h"
#include "engine/application.h"
#include "render/debug_draw.h"
#include "render/renderer.h"

#include <IconsLucide.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <ImGuizmo.h>
#include <stdexcept>
#include <utility>

namespace editor {

extern const unsigned char kRobotoFontData[];
extern const std::size_t kRobotoFontDataSize;
extern const unsigned char kLucideFontData[];
extern const std::size_t kLucideFontDataSize;

EditorLayer::EditorLayer()
        : engine::Layer("EditorLayer") {}

EditorLayer::~EditorLayer() { stop(); }

EditorActions& EditorLayer::actions() {
    if (!actions_) throw std::logic_error("Editor actions require an attached editor layer");
    return *actions_;
}

void EditorLayer::play() {
    if (session_.playing()) return;
    viewport_.release_camera();
    session_.begin_play();
    if (!session_.uses_primary_camera()) {
        base::log::warn("[editor] scene has no primary camera; using the editor camera while playing");
    }
}

void EditorLayer::stop() { session_.end_play(); }

void EditorLayer::on_attach() {
    base_window_title_ = application().get_window().title();
    imgui_   = std::make_unique<apps::ImGuiIntegration>(
        application().get_window(),
        application().get_graphics_device(),
        application().get_graphics_api(),
        [] {
            ImGuiIO& io = ImGui::GetIO();

            ImFontConfig text_cfg;
            text_cfg.FontDataOwnedByAtlas = false;
            text_cfg.OversampleH          = 2;
            text_cfg.OversampleV          = 2;
            io.Fonts->AddFontFromMemoryTTF(
                const_cast<unsigned char*>(kRobotoFontData),
                static_cast<int>(kRobotoFontDataSize),
                15.0f, &text_cfg);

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
                16.0f, &icon_cfg, icon_ranges);
        });
    ui::apply_editor_style();
    auto& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    io.IniFilename                       = "vulcal_editor.ini";
    io.ConfigWindowsMoveFromTitleBarOnly = true;

    renderer_                            = std::make_unique<vulchovy::render::Renderer>(application().get_graphics_device());
    gpu_resources_                       = std::make_unique<vulcal::asset::GPUResourceRegistry>(assets_, *renderer_);
    extractor_                           = std::make_unique<vulcal::scene::SceneExtractor>(*gpu_resources_);
    actions_                             = std::make_unique<EditorActions>(session_, assets_, *gpu_resources_);
    new_project_dialog_                  = std::make_unique<NewProjectDialog>(session_, *actions_);
    build_settings_dialog_               = std::make_unique<BuildSettingsDialog>(session_, *actions_);
    error_dialog_                        = std::make_unique<ErrorDialog>();

    registry_.add_plugin<ProjectPlugin>(*actions_, *new_project_dialog_, *build_settings_dialog_, viewport_);
    registry_.add_plugin<ScenePlugin>(*actions_, [this] { play(); });
    registry_.add_plugin<ViewPlugin>(view_, viewport_);
    registry_.add_plugin<EntityPlugin>();
    registry_.add_plugin<AssetPlugin>(*actions_);
    registry_.add_plugin<ComponentDrawers>();
    actions_->new_scene();
    const auto entity_count = session_.scene().registry().view<vulcal::scene::TagComponent>().size();
    base::log::info("[editor] Editor initialized with {} entities", entity_count);
}

void EditorLayer::on_detach() {
    stop();
    registry_.clear();
    viewport_.release_resources();
    error_dialog_.reset();
    build_settings_dialog_.reset();
    new_project_dialog_.reset();
    actions_.reset();
    imgui_.reset();
    extractor_.reset();
    gpu_resources_.reset();
    assets_.clear();
    renderer_.reset();
    application().get_window().set_title(base_window_title_);
}

void EditorLayer::draw_workspace() {
    const EditorContext context(session_);
    actions_->run_guarded([&] {
        const auto id = draw_main_menu(registry_, context);
        if (!id.empty()) registry_.execute(id, context);
    });

    const auto* viewport    = ImGui::GetMainViewport();
    const ImGuiID dockspace = ImGui::GetID("EditorDockSpace");
    if (view_.reset_layout_ || ImGui::DockBuilderGetNode(dockspace) == nullptr) {
        // DockBuilder's internal API is confined to initial layout creation.
        ImGui::DockBuilderRemoveNode(dockspace);
        ImGui::DockBuilderAddNode(dockspace, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(dockspace, viewport->WorkSize);
        ImGuiID center      = dockspace;
        const ImGuiID left  = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.18f, nullptr, &center);
        const ImGuiID right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.28f, nullptr, &center);
        ImGui::DockBuilderDockWindow("Hierarchy", left);
        ImGui::DockBuilderDockWindow("Inspector", right);
        ImGui::DockBuilderDockWindow("Viewport", center);
        ImGui::DockBuilderFinish(dockspace);
        view_.reset_layout_ = false;
    }
    ImGui::DockSpaceOverViewport(dockspace, viewport);
}

void EditorLayer::on_update(base::Timestep dt) {
    VULCAL_PROFILE_SCOPE();
    session_.update_play(dt.get_seconds());
    imgui_->begin_frame();
    ImGuizmo::BeginFrame();
    draw_workspace();
    actions_->run_guarded([&] { hierarchy_.draw(session_, registry_, view_.hierarchy_open_); });
    actions_->run_guarded([&] { inspector_.draw(session_, registry_, view_.inspector_open_); });
    viewport_.draw(view_.viewport_open_, application().get_graphics_device(), imgui_->renderer(), &session_);
    new_project_dialog_->draw();
    build_settings_dialog_->draw();
    if (!session_.playing()) {
        viewport_.update_camera(dt.get_seconds(), application().get_window().handle());
    }
    if (const auto id = pressed_shortcut(registry_, viewport_.controlling_camera()); !id.empty()) {
        actions_->run_guarded([&] { registry_.execute(id, EditorContext(session_)); });
    }
    if (auto error = actions_->take_error()) error_dialog_->open(std::move(*error));
    error_dialog_->draw();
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

    auto pick_request = viewport_.visible() ? viewport_.take_pick_request() : std::nullopt;
    auto debug_lines  = vulchovy::render::DebugDraw::take_lines();

    renderer_->begin_frame();
    try {
        renderer_->execute_graph([&](vulchovy::render::fg::FrameGraph& fg, vulchovy::render::fg::Blackboard& bb) {
            vulchovy::render::fg::ImageHandle viewport_color{};
            if (viewport_.visible()) {
                vulcal::scene::SceneExtractor::Options options;
                options.aspect_ = viewport_.aspect();
                if (!session_.uses_primary_camera()) {
                    options.camera_override_ = viewport_.camera_data();
                }
                const auto main = vulchovy::render::import_render_attachments(fg, "Viewport", viewport_.attachments());
                bb.add<vulchovy::render::MainTargetData>(main);
                const auto render_data = extractor_->extract(session_.scene(), options);
                renderer_->add_scene_passes(fg, bb, render_data);

                if (view_.show_debug_lines_ && !debug_lines.empty()) {
                    vulchovy::render::DebugDrawData debug_data;
                    debug_data.lines = std::move(debug_lines);
                    renderer_->add_debug_pass(fg, bb, render_data.camera_, debug_data);
                }

                if (pick_request) {
                    renderer_->add_pick_passes(fg, bb, render_data, *pick_request);
                }
                viewport_color = main.color;
            }

            const auto bb_handles = fg.import_backbuffer("Window", window.width(), window.height());
            const vulchovy::render::fg::ImageHandle sampled[]{ viewport_color };
            imgui_->add_to_graph(fg, bb_handles.color,
                                 viewport_color ? std::span{ sampled } : std::span<const vulchovy::render::fg::ImageHandle>{});
        });
    } catch (...) {
        renderer_->abort_frame();
        throw;
    }
    renderer_->end_frame();

    if (pick_request) {
        const std::uint32_t pick_id = renderer_->wait_and_read_pick_id();
        vulcal::scene::Entity picked;
        if (pick_id != 0 && session_.has_scene()) {
            const vulcal::scene::Entity candidate{ static_cast<entt::entity>(pick_id - 1u), session_.scene() };
            if (candidate.valid()) {
                picked = candidate;
            }
        }
        session_.select(picked);
    }
}

} // namespace editor
