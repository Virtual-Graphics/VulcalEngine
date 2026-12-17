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
#include "engine/application.h"
#include "render/debug_draw.h"
#include "render/renderer.h"
#include "scene/scene_debug_draw.h"

#include <IconsLucide.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <ImGuizmo.h>
#include <stdexcept>
#include <utility>

namespace editor {
namespace {

void apply_modern_editor_style() {
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding       = 2.0f;
    style.ChildRounding        = 2.0f;
    style.FrameRounding        = 2.0f;
    style.PopupRounding        = 2.0f;
    style.ScrollbarRounding    = 2.0f;
    style.GrabRounding         = 2.0f;
    style.TabRounding          = 2.0f;
    style.WindowBorderSize     = 1.0f;
    style.ChildBorderSize      = 1.0f;
    style.PopupBorderSize      = 1.0f;
    style.FrameBorderSize      = 0.0f;
    style.TabBorderSize        = 0.0f;
    style.DockingSeparatorSize = 2.0f;
    style.ScrollbarSize        = 11.0f;
    style.GrabMinSize          = 8.0f;

    ImVec4* c = style.Colors;
    c[ImGuiCol_Text]                  = { 0.91f, 0.93f, 0.96f, 1.00f };
    c[ImGuiCol_TextDisabled]          = { 0.50f, 0.54f, 0.62f, 1.00f };
    c[ImGuiCol_WindowBg]              = { 0.10f, 0.11f, 0.13f, 1.00f };
    c[ImGuiCol_ChildBg]               = { 0.09f, 0.10f, 0.12f, 1.00f };
    c[ImGuiCol_PopupBg]               = { 0.12f, 0.13f, 0.16f, 0.98f };
    c[ImGuiCol_Border]                = { 0.18f, 0.20f, 0.25f, 1.00f };
    c[ImGuiCol_BorderShadow]          = { 0.00f, 0.00f, 0.00f, 0.00f };
    c[ImGuiCol_FrameBg]               = { 0.14f, 0.16f, 0.20f, 1.00f };
    c[ImGuiCol_FrameBgHovered]        = { 0.18f, 0.20f, 0.25f, 1.00f };
    c[ImGuiCol_FrameBgActive]         = { 0.22f, 0.25f, 0.31f, 1.00f };
    c[ImGuiCol_TitleBg]               = { 0.07f, 0.08f, 0.10f, 1.00f };
    c[ImGuiCol_TitleBgActive]         = { 0.10f, 0.11f, 0.13f, 1.00f };
    c[ImGuiCol_TitleBgCollapsed]      = { 0.07f, 0.08f, 0.10f, 0.75f };
    c[ImGuiCol_MenuBarBg]             = { 0.08f, 0.09f, 0.11f, 1.00f };
    c[ImGuiCol_ScrollbarBg]           = { 0.08f, 0.09f, 0.11f, 0.60f };
    c[ImGuiCol_ScrollbarGrab]         = { 0.24f, 0.27f, 0.33f, 1.00f };
    c[ImGuiCol_ScrollbarGrabHovered]  = { 0.31f, 0.35f, 0.42f, 1.00f };
    c[ImGuiCol_ScrollbarGrabActive]   = { 0.38f, 0.43f, 0.52f, 1.00f };
    c[ImGuiCol_CheckMark]             = { 0.23f, 0.51f, 0.96f, 1.00f };
    c[ImGuiCol_SliderGrab]            = { 0.23f, 0.51f, 0.96f, 1.00f };
    c[ImGuiCol_SliderGrabActive]      = { 0.38f, 0.65f, 0.98f, 1.00f };
    c[ImGuiCol_Button]                = { 0.16f, 0.18f, 0.23f, 1.00f };
    c[ImGuiCol_ButtonHovered]         = { 0.21f, 0.24f, 0.30f, 1.00f };
    c[ImGuiCol_ButtonActive]          = { 0.23f, 0.51f, 0.96f, 1.00f };
    c[ImGuiCol_Header]                = { 0.16f, 0.18f, 0.23f, 1.00f };
    c[ImGuiCol_HeaderHovered]         = { 0.20f, 0.23f, 0.29f, 1.00f };
    c[ImGuiCol_HeaderActive]          = { 0.23f, 0.51f, 0.96f, 0.85f };
    c[ImGuiCol_Separator]             = { 0.18f, 0.20f, 0.25f, 1.00f };
    c[ImGuiCol_SeparatorHovered]      = { 0.23f, 0.51f, 0.96f, 0.78f };
    c[ImGuiCol_SeparatorActive]       = { 0.23f, 0.51f, 0.96f, 1.00f };
    c[ImGuiCol_ResizeGrip]            = { 0.23f, 0.51f, 0.96f, 0.20f };
    c[ImGuiCol_ResizeGripHovered]     = { 0.23f, 0.51f, 0.96f, 0.67f };
    c[ImGuiCol_ResizeGripActive]      = { 0.23f, 0.51f, 0.96f, 0.95f };
    c[ImGuiCol_Tab]                   = { 0.09f, 0.10f, 0.12f, 1.00f };
    c[ImGuiCol_TabHovered]            = { 0.18f, 0.21f, 0.27f, 1.00f };
    c[ImGuiCol_TabSelected]           = { 0.14f, 0.16f, 0.20f, 1.00f };
    c[ImGuiCol_TabSelectedOverline]   = { 0.23f, 0.51f, 0.96f, 1.00f };
    c[ImGuiCol_TabDimmed]             = { 0.08f, 0.09f, 0.11f, 1.00f };
    c[ImGuiCol_TabDimmedSelected]     = { 0.12f, 0.13f, 0.16f, 1.00f };
    c[ImGuiCol_DockingPreview]        = { 0.23f, 0.51f, 0.96f, 0.45f };
    c[ImGuiCol_DockingEmptyBg]        = { 0.07f, 0.08f, 0.10f, 1.00f };
    c[ImGuiCol_TableHeaderBg]         = { 0.13f, 0.15f, 0.18f, 1.00f };
    c[ImGuiCol_TableBorderStrong]     = { 0.18f, 0.20f, 0.25f, 1.00f };
    c[ImGuiCol_TableBorderLight]      = { 0.14f, 0.16f, 0.20f, 1.00f };
    c[ImGuiCol_TableRowBg]            = { 0.00f, 0.00f, 0.00f, 0.00f };
    c[ImGuiCol_TableRowBgAlt]         = { 1.00f, 1.00f, 1.00f, 0.025f };
    c[ImGuiCol_TextSelectedBg]        = { 0.23f, 0.51f, 0.96f, 0.35f };
    c[ImGuiCol_DragDropTarget]        = { 0.23f, 0.51f, 0.96f, 0.90f };
    c[ImGuiCol_NavHighlight]          = { 0.23f, 0.51f, 0.96f, 1.00f };
}

} // namespace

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
    if (context_.playing()) return;
    viewport_.release_camera();
    context_.begin_play();
    if (renderer_) renderer_->reset_temporal_history();
    if (!context_.uses_primary_camera()) {
        base::log::warn("[editor] scene has no primary camera; using the editor camera while playing");
    }
    try {
        if (physics_system_2d_) physics_system_2d_->start(context_.scene());
        if (physics_system_3d_) physics_system_3d_->start(context_.scene());
        if (audio_system_) audio_system_->start(context_.scene());
        script_runtime_.start(context_.scene(), context_.project_directory());
    } catch (...) {
        stop();
        throw;
    }
}

void EditorLayer::stop() {
    script_runtime_.stop();
    if (physics_system_2d_) physics_system_2d_->stop();
    if (physics_system_3d_) physics_system_3d_->stop();
    if (audio_system_) audio_system_->stop();
    if (actions_) actions_->stop_audio_preview();
    context_.end_play();
    if (renderer_) renderer_->reset_temporal_history();
}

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
            icon_cfg.FontDataOwnedByAtlas = false;
            icon_cfg.OversampleH          = 2;
            icon_cfg.OversampleV          = 2;
            icon_cfg.GlyphOffset          = ImVec2{ 0.0f, 2.5f };
            static constexpr ImWchar icon_ranges[] = { ICON_MIN_LC, ICON_MAX_16_LC, 0 };
            io.Fonts->AddFontFromMemoryTTF(
                const_cast<unsigned char*>(kLucideFontData),
                static_cast<int>(kLucideFontDataSize),
                15.0f, &icon_cfg, icon_ranges);
        });
    apply_modern_editor_style();
    auto& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    io.IniFilename                       = "vulcal_editor.ini";
    io.ConfigWindowsMoveFromTitleBarOnly = true;

    renderer_                            = std::make_unique<vulchovy::render::Renderer>(application().get_graphics_device());
    gpu_resources_                       = std::make_unique<vulcal::asset::GPUResourceRegistry>(assets_, *renderer_);
    extractor_                           = std::make_unique<vulcal::scene::SceneExtractor>(*gpu_resources_);
    audio_engine_                        = std::make_unique<vulcal::audio::AudioEngine>();
    audio_system_                        = std::make_unique<vulcal::audio::AudioSystem>(*audio_engine_, assets_);
    physics_system_2d_                   = std::make_unique<vulcal::physics::PhysicsSystem2D>();
    physics_system_3d_                   = std::make_unique<vulcal::physics::PhysicsSystem3D>();
    script_runtime_.set_audio_system(audio_system_.get());
    script_runtime_.set_physics_system_2d(physics_system_2d_.get());
    script_runtime_.set_physics_system_3d(physics_system_3d_.get());
    actions_                             = std::make_unique<EditorActions>(context_, assets_, *gpu_resources_);
    actions_->set_audio_engine(audio_engine_.get());
    new_project_dialog_                  = std::make_unique<NewProjectDialog>(context_, *actions_);
    build_settings_dialog_               = std::make_unique<BuildSettingsDialog>(context_, *actions_);
    error_dialog_                        = std::make_unique<ErrorDialog>();

    actions_->new_scene();
    const auto entity_count = context_.scene().registry().view<vulcal::scene::TagComponent>().size();
    base::log::info("[editor] Editor initialized with {} entities", entity_count);
}

void EditorLayer::on_detach() {
    stop();
    viewport_.release_resources();
    error_dialog_.reset();
    build_settings_dialog_.reset();
    new_project_dialog_.reset();
    actions_.reset();
    script_runtime_.set_physics_system_3d(nullptr);
    script_runtime_.set_physics_system_2d(nullptr);
    script_runtime_.set_audio_system(nullptr);
    physics_system_3d_.reset();
    physics_system_2d_.reset();
    audio_system_.reset();
    audio_engine_.reset();
    imgui_.reset();
    extractor_.reset();
    gpu_resources_.reset();
    assets_.clear();
    renderer_.reset();
    application().get_window().set_title(base_window_title_);
}

void EditorLayer::draw_file_menu() {
    if (!ImGui::BeginMenu("File")) return;

    ImGui::BeginDisabled(context_.playing());

    if (ImGui::MenuItem("New Project...")) {
        viewport_.release_camera();
        new_project_dialog_->open();
    }
    if (ImGui::MenuItem("Open Project...")) actions_->run_guarded([this] { actions_->open_project(); });

    ImGui::Separator();

    ImGui::BeginDisabled(!context_.has_project());
    if (ImGui::MenuItem("Build Settings...", nullptr, false, context_.has_project())) {
        build_settings_dialog_->open();
    }
    if (ImGui::MenuItem("Build", nullptr, false, context_.has_project() && !context_.playing()))
        actions_->run_guarded([this] { actions_->build_project(); });
    ImGui::Separator();
    if (ImGui::MenuItem("New Scene", "Ctrl+N")) actions_->run_guarded([this] { actions_->new_scene(); });
    if (ImGui::MenuItem("Open Scene...", "Ctrl+O")) actions_->run_guarded([this] { actions_->open_scene(); });

    ImGui::BeginDisabled(!context_.has_scene());
    if (ImGui::MenuItem("Save Scene", "Ctrl+S")) actions_->run_guarded([this] { actions_->save_scene(); });
    if (ImGui::MenuItem("Save Scene As...", "Ctrl+Shift+S")) actions_->run_guarded([this] { actions_->save_scene_as(); });
    ImGui::EndDisabled();

    ImGui::EndDisabled();

    ImGui::EndDisabled();

    ImGui::EndMenu();
}

void EditorLayer::handle_shortcuts() {
    if (context_.playing() || viewport_.controlling_camera() || ImGui::GetIO().WantTextInput ||
        ImGui::IsAnyItemActive() || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
        return;

    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_D, ImGuiInputFlags_RouteGlobal)) {
        actions_->run_guarded([this] { context_.duplicate_selected_entity(); });
        return;
    }

    if (!context_.has_project()) return;

    const bool new_scene     = ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_N, ImGuiInputFlags_RouteGlobal);
    const bool open_scene    = ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_O, ImGuiInputFlags_RouteGlobal);
    const bool save_scene_as = ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S, ImGuiInputFlags_RouteGlobal);
    const bool save_scene    = ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_S, ImGuiInputFlags_RouteGlobal);
    if (new_scene) {
        actions_->run_guarded([this] { actions_->new_scene(); });
    } else if (open_scene) {
        actions_->run_guarded([this] { actions_->open_scene(); });
    } else if (context_.has_scene() && save_scene_as) {
        actions_->run_guarded([this] { actions_->save_scene_as(); });
    } else if (context_.has_scene() && save_scene) {
        actions_->run_guarded([this] { actions_->save_scene(); });
    }

    if (!context_.playing() && !viewport_.controlling_camera() &&
        !ImGui::GetIO().WantTextInput && !ImGui::GetIO().KeyCtrl) {
        if (ImGui::IsKeyPressed(ImGuiKey_Q)) viewport_.set_gizmo_operation(GizmoOperation::None);
        else if (ImGui::IsKeyPressed(ImGuiKey_W)) viewport_.set_gizmo_operation(GizmoOperation::Translate);
        else if (ImGui::IsKeyPressed(ImGuiKey_E)) viewport_.set_gizmo_operation(GizmoOperation::Rotate);
        else if (ImGui::IsKeyPressed(ImGuiKey_R)) viewport_.set_gizmo_operation(GizmoOperation::Scale);
    }
}

void EditorLayer::draw_workspace() {
    if (ImGui::BeginMainMenuBar()) {
        draw_file_menu();
        if (ImGui::BeginMenu("Scene")) {
            if (ImGui::MenuItem("Play", nullptr, false, context_.has_scene() && !context_.playing()))
                actions_->run_guarded([this] { play(); });
            if (ImGui::MenuItem("Stop", nullptr, false, context_.playing()))
                actions_->run_guarded([this] { stop(); });
            ImGui::Separator();
            if (ImGui::MenuItem("Import Model (.gltf / .glb / .fbx)...", nullptr, false,
                                context_.has_project() && context_.has_scene() && !context_.playing()))
                actions_->run_guarded([this] { actions_->import_model_asset(); });
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("View")) {
            ImGui::MenuItem("Hierarchy", nullptr, &hierarchy_open_);
            ImGui::MenuItem("Inspector", nullptr, &inspector_open_);
            ImGui::MenuItem("Viewport", nullptr, &viewport_open_);
            ImGui::MenuItem("Asset Browser", nullptr, &asset_browser_open_);
            ImGui::MenuItem("Debug", nullptr, &debug_open_);
            ImGui::Separator();
            ImGui::MenuItem("Editor Grid", nullptr, &show_grid_);
            ImGui::MenuItem("Debug Lines", nullptr, &show_debug_lines_);
            ImGui::Separator();
            if (ImGui::MenuItem("Reset Layout")) {
                reset_layout_   = true;
                hierarchy_open_ = inspector_open_ = viewport_open_ = asset_browser_open_ = debug_open_ = true;
            }
            ImGui::EndMenu();
        }
        ImGui::Separator();
        ImGui::Text("%.1f FPS", ImGui::GetIO().Framerate);
        ImGui::EndMainMenuBar();
    }

    const auto* viewport    = ImGui::GetMainViewport();
    const ImGuiID dockspace = ImGui::GetID("EditorDockSpace");
    if (reset_layout_ || ImGui::DockBuilderGetNode(dockspace) == nullptr) {
        // DockBuilder's internal API is confined to initial layout creation.
        ImGui::DockBuilderRemoveNode(dockspace);
        ImGui::DockBuilderAddNode(dockspace, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(dockspace, viewport->WorkSize);
        ImGuiID center            = dockspace;
        const ImGuiID left        = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.18f, nullptr, &center);
        ImGuiID right             = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.28f, nullptr, &center);
        const ImGuiID right_down  = ImGui::DockBuilderSplitNode(right, ImGuiDir_Down, 0.34f, nullptr, &right);
        const ImGuiID center_down = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.28f, nullptr, &center);
        ImGui::DockBuilderDockWindow("Hierarchy", left);
        ImGui::DockBuilderDockWindow("Inspector", right);
        ImGui::DockBuilderDockWindow("Debug", right_down);
        ImGui::DockBuilderDockWindow("Asset Browser", center_down);
        ImGui::DockBuilderDockWindow("Viewport", center);
        ImGui::DockBuilderFinish(dockspace);
        reset_layout_ = false;
    }
    ImGui::DockSpaceOverViewport(dockspace, viewport);
}

void EditorLayer::on_update(base::Timestep dt) {
    VULCAL_PROFILE_SCOPE();
    if (context_.playing()) {
        script_runtime_.update(dt.get_seconds());
        if (physics_system_2d_) physics_system_2d_->update(context_.scene(), dt.get_seconds());
        if (physics_system_3d_) physics_system_3d_->update(context_.scene(), dt.get_seconds());
        if (audio_system_) audio_system_->update(context_.scene());
    } else if (audio_engine_) {
        audio_engine_->gc_finished();
    }
    imgui_->begin_frame();
    ImGuizmo::BeginFrame();
    draw_workspace();
    hierarchy_.draw(context_, hierarchy_open_);
    inspector_.draw(context_, inspector_open_, actions_.get());
    viewport_.draw(viewport_open_, application().get_graphics_device(), imgui_->renderer(), &context_, actions_.get());
    asset_browser_.draw(context_, asset_browser_open_, actions_.get());
    {
        DebugPanelInput debug_input{};
        debug_input.frame_time_seconds = dt.get_seconds();
        debug_input.render_stats       = renderer_ ? renderer_->last_stats() : vulchovy::render::RenderStats{};
        if (viewport_.visible()) {
            const auto& att             = viewport_.attachments();
            debug_input.viewport_width  = att.width;
            debug_input.viewport_height = att.height;
        }
        if (context_.has_scene()) {
            debug_input.entity_count = context_.scene().registry().view<vulcal::scene::TagComponent>().size();
        }
        debug_input.playing           = context_.playing();
        debug_input.using_primary_cam = context_.uses_primary_camera();
        debug_input.camera_position   = viewport_.camera_data().position_;
        debug_input.max_anisotropy     = application().get_graphics_device().limits().max_sampler_anisotropy;
        debug_input.show_grid          = &show_grid_;
        debug_input.show_debug_lines   = &show_debug_lines_;
        debug_input.debug_draw_options = &debug_draw_options_;
        debug_panel_.draw(debug_open_, debug_input);
    }
    new_project_dialog_->draw();
    build_settings_dialog_->draw();
    if (!context_.playing()) {
        viewport_.update_camera(dt.get_seconds(), application().get_window().handle());
    }
    handle_shortcuts();
    if (auto error = actions_->take_error()) error_dialog_->open(std::move(*error));
    error_dialog_->draw();
    imgui_->end_frame();
    update_window_title();
}

void EditorLayer::update_window_title() {
    auto title = base_window_title_;
    if (context_.has_scene()) {
        title += " - ";
        title += base::path_to_utf8(context_.suggested_scene_name());
        if (context_.scene_dirty()) title += " *";
    }
    application().get_window().set_title(std::move(title));
}

void EditorLayer::on_render() {
    VULCAL_PROFILE_SCOPE();
    const auto& window = application().get_window();
    if (window.width() == 0 || window.height() == 0) return;

    auto pick_request = viewport_.visible() ? viewport_.take_pick_request() : std::nullopt;
    if (show_debug_lines_ && context_.has_scene()) {
        debug_draw_options_.gpu_resources   = gpu_resources_.get();
        debug_draw_options_.selected_entity = context_.selected_entity()
                                                      ? context_.selected_entity().handle()
                                                      : entt::null;
        debug_draw_options_.camera_aspect   = viewport_.aspect();
        vulcal::scene::draw_scene_debug(context_.scene(), debug_draw_options_);
    }
    auto debug_lines  = vulchovy::render::DebugDraw::take_lines();

    renderer_->begin_frame();
    try {
        renderer_->execute_graph([&](vulchovy::render::fg::FrameGraph& fg, vulchovy::render::fg::Blackboard& bb) {
            vulchovy::render::fg::ImageHandle viewport_color{};
            if (viewport_.visible()) {
                vulcal::scene::SceneExtractor::Options options;
                options.aspect_ = viewport_.aspect();
                if (!context_.uses_primary_camera()) {
                    options.camera_override_ = viewport_.camera_data();
                }
                const auto main = vulchovy::render::import_render_attachments(fg, "Viewport", viewport_.attachments());
                bb.add<vulchovy::render::MainTargetData>(main);
                options.viewport_width_  = main.width;
                options.viewport_height_ = main.height;
                const auto render_data = extractor_->extract(context_.scene(), options);
                renderer_->add_scene_passes(fg, bb, render_data);

                if (!context_.playing() && show_grid_) {
                    renderer_->add_grid_pass(fg, bb, render_data.camera_);
                }

                if (show_debug_lines_ && !debug_lines.empty()) {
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
        if (pick_id != 0 && context_.has_scene()) {
            const vulcal::scene::Entity candidate{ static_cast<entt::entity>(pick_id - 1u), context_.scene() };
            if (candidate.valid()) {
                picked = candidate;
            }
        }
        context_.select(picked);
    }
}

} // namespace editor
