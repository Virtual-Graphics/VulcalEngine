#include "vulcal_editor/panels/viewport_panel.h"
#include "vulcal_editor/core/editor_registry.h"

#include <IconsLucide.h>
#include <ImGuizmo.h>
#include <utility>

namespace editor {
namespace {

void select_pick(EditorSession& session, std::uint32_t pick_id) {
    vulcal::scene::Entity picked;
    if (pick_id != 0 && session.has_scene()) {
        const vulcal::scene::Entity candidate{ static_cast<entt::entity>(pick_id - 1u), session.scene() };
        if (candidate.valid()) picked = candidate;
    }
    session.select(picked);
}

} // namespace

void ViewportPlugin::register_editor(PluginRegistration& r) {
    using namespace vulcal::reflect;
    r.types().type<CameraPreferences>("viewport.preferences")
        .property("move_speed", &CameraPreferences::move_speed_, DisplayName{ "Movement Speed" }, Range{ 0.1, 100 }, Step{ 0.1 })
        .property("mouse_sensitivity", &CameraPreferences::mouse_sensitivity_, Range{ 0.01, 2 }, Step{ 0.01 })
        .property("scroll_multiplier", &CameraPreferences::scroll_multiplier_, Range{ 1, 3 }, Step{ 0.01 })
        .property("invert_y", &CameraPreferences::invert_y_, DisplayName{ "Invert Y Axis" });
    r.preferences(preferences_, {
        .category_ = "Navigation", .title_ = "Viewport Camera", .icon_ = ICON_LC_ORBIT,
        .description_ = "Control the editor camera in all workspaces. Scene cameras are unaffected.",
        .on_change_ = [this] { viewport_.configure_camera(preferences_); },
    }, [](const CameraPreferences& p) {
        if (!(p.move_speed_ >= 0.1f && p.move_speed_ <= 100 && p.mouse_sensitivity_ >= 0.01f &&
              p.mouse_sensitivity_ <= 2 && p.scroll_multiplier_ >= 1 && p.scroll_multiplier_ <= 3))
            throw std::invalid_argument("Invalid camera navigation settings");
    });

    r.types().type<GizmoOperation>("viewport.operation")
        .value("None", GizmoOperation::None).value("Translate", GizmoOperation::Translate)
        .value("Rotate", GizmoOperation::Rotate).value("Scale", GizmoOperation::Scale);
    r.types().type<GizmoMode>("viewport.mode").value("Local", GizmoMode::Local).value("World", GizmoMode::World);
    r.types().type<ViewportWorkspaceState>("viewport.state")
        .property("gizmo_operation", &ViewportWorkspaceState::operation_)
        .property("gizmo_mode", &ViewportWorkspaceState::mode_)
        .property("show_debug_lines", &ViewportWorkspaceState::debug_lines_);
    r.workspace_state(viewport_.workspace_state());

    r.window({ .id_ = "viewport", .title_ = "Viewport", .dock_ = DockArea::Center,
               .icon_ = ICON_LC_BOX, .canvas_ = true, .legacy_name_ = "Viewport" });
    r.panel({ "viewport.scene", "viewport", Region::Content, [this](UILayout& ui, const EditorContext& context) {
        viewport_.draw_contents(device_, renderer_, context, ui.actions());
    } });
    r.frame_hooks({
        .begin_ = [this](const EditorContext&) {
            ImGuizmo::BeginFrame();
            viewport_.begin_frame();
        },
        .input_ = [this](const EditorContext& ctx, float seconds, SDL_Window* window) {
            if (ctx.session().playing()) viewport_.release_camera();
            else viewport_.update_camera(seconds, window);
            return viewport_.controlling_camera();
        },
        .render_ = [this](const EditorContext& ctx, EditorRenderFrame& frame) {
            using namespace vulchovy::render;
            read_pick_ = false;
            if (!viewport_.visible() || !ctx.session().has_scene()) return;
            vulcal::scene::SceneExtractor::Options options;
            options.aspect_ = viewport_.aspect();
            if (!ctx.session().uses_primary_camera()) options.camera_override_ = viewport_.camera_data();
            const auto main = import_render_attachments(frame.graph_, "Viewport", viewport_.attachments());
            frame.blackboard_.add<MainTargetData>(main);
            const auto data = extractor_.extract(ctx.session().scene(), options);
            frame.renderer_.add_scene_passes(frame.graph_, frame.blackboard_, data);
            if (viewport_.workspace_state().debug_lines_ && !frame.debug_.lines.empty())
                frame.renderer_.add_debug_pass(frame.graph_, frame.blackboard_, data.camera_, frame.debug_);
            if (const auto pick = viewport_.take_pick_request()) {
                frame.renderer_.add_pick_passes(frame.graph_, frame.blackboard_, data, *pick);
                read_pick_ = true;
            }
            frame.sampled_.push_back(main.color);
        },
        .after_render_ = [this](const EditorContext& ctx, vulchovy::render::Renderer& renderer) {
            if (std::exchange(read_pick_, false)) select_pick(ctx.session(), renderer.wait_and_read_pick_id());
        },
    });

    r.add_operator({ "view.debug_lines", "Debug Lines", {}, [this](const EditorContext& ctx) {
        auto& lines = viewport_.workspace_state().debug_lines_;
        lines = !lines;
        ctx.workspace().mark_dirty();
        return OperatorResult::Finished;
    }, [this](const EditorContext&) { return viewport_.workspace_state().debug_lines_; } });
    r.menu("View", "view.debug_lines", true);

    const auto editing = [](const EditorContext& ctx) { return !ctx.session().playing(); };
    const auto gizmo = [&](const char* id, const char* label, const char* icon, ImGuiKey key, GizmoOperation mode) {
        r.add_operator({ id, label, editing, [this, mode](const EditorContext& ctx) {
            if (viewport_.gizmo_operation() != mode) {
                viewport_.set_gizmo_operation(mode);
                ctx.workspace().mark_dirty();
            }
            return OperatorResult::Finished;
        }, [this, mode](const EditorContext&) { return viewport_.gizmo_operation() == mode; }, {}, icon });
        r.bind(key, id);
    };
    gizmo("viewport.select", "Select", ICON_LC_MOUSE_POINTER, ImGuiKey_Q, GizmoOperation::None);
    gizmo("viewport.translate", "Move", ICON_LC_MOVE, ImGuiKey_W, GizmoOperation::Translate);
    gizmo("viewport.rotate", "Rotate", ICON_LC_ROTATE_CW, ImGuiKey_E, GizmoOperation::Rotate);
    gizmo("viewport.scale", "Scale", ICON_LC_SCALING, ImGuiKey_R, GizmoOperation::Scale);
    r.add_operator({ "viewport.toggle_space", "Local Space", editing, [this](const EditorContext& ctx) {
        ctx.workspace().mark_dirty();
        viewport_.set_gizmo_mode(viewport_.gizmo_mode() == GizmoMode::Local ? GizmoMode::World : GizmoMode::Local);
        return OperatorResult::Finished;
    }, [this](const EditorContext&) { return viewport_.gizmo_mode() == GizmoMode::Local; } });
}

} // namespace editor
