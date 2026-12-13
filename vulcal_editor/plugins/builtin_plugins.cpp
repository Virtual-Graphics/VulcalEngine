#include "vulcal_editor/plugins/builtin_plugins.h"

#include "vulcal_editor/core/editor_context.h"
#include "vulcal_editor/core/editor_registry.h"
#include "vulcal_editor/dialogs/build_settings_dialog.h"
#include "vulcal_editor/dialogs/new_project_dialog.h"
#include "vulcal_editor/editor_actions.h"
#include "vulcal_editor/panels/viewport_panel.h"

#include <IconsLucide.h>

namespace editor {
namespace {

bool editing(const EditorContext& ctx) { return !ctx.session().playing(); }
bool project_open(const EditorContext& ctx) { return editing(ctx) && ctx.session().has_project(); }
bool editable_project_scene(const EditorContext& ctx) { return ctx.session().has_project() && ctx.session().can_edit_scene(); }
OperatorResult operator_result(bool accepted) { return accepted ? OperatorResult::Finished : OperatorResult::Cancelled; }

template<typename Component>
bool selected_with(const EditorContext& ctx) {
    const auto target = ctx.target_entity();
    return editable_project_scene(ctx) && target && target == ctx.session().selected_entity() && target.has_component<Component>();
}

} // namespace

void ProjectPlugin::register_editor(PluginRegistration& r) {
    r.add_operator({ "project.new", "New Project...", editing, [this](const EditorContext&) {
        viewport_.release_camera();
        new_project_.open();
        return OperatorResult::Finished;
    }, {}, {}, ICON_LC_FOLDER_PLUS });
    r.add_operator({ "project.open", "Open Project...", editing,
                     [this](const EditorContext&) { return operator_result(actions_.open_project()); }, {}, {}, ICON_LC_FOLDER_OPEN });
    r.add_operator({ "project.build_settings", "Build Settings...", project_open, [this](const EditorContext&) {
        settings_.open();
        return OperatorResult::Finished;
    } });
    r.add_operator({ "project.build", "Build", project_open, [this](const EditorContext&) {
        actions_.build_project();
        return OperatorResult::Finished;
    } });
    r.toolbar("project.new");
    r.toolbar("project.open");
    r.menu("File", "project.new");
    r.menu("File", "project.open");
    r.menu("File", "project.build_settings", true);
    r.menu("File", "project.build");
}

void AssetPlugin::register_editor(PluginRegistration& r) {
    using namespace vulcal::scene;
    const auto picker = [&](const char* id, const char* label, Operator::Predicate poll, bool (EditorActions::*choose)()) {
        r.add_operator({ .id_ = id, .label_ = label, .poll_ = std::move(poll),
            .execute_ = [this, choose](const EditorContext&) { return operator_result((actions_.*choose)()); },
            .icon_ = ICON_LC_FOLDER_OPEN });
    };
    picker("asset.import_mesh", "Import mesh", selected_with<MeshRendererComponent>, &EditorActions::import_mesh_asset);
    picker("asset.import_material", "Import material", selected_with<MeshRendererComponent>, &EditorActions::import_material_asset);
    picker("asset.import_texture", "Import texture", selected_with<SpriteRendererComponent>, &EditorActions::import_texture_asset);
    picker("asset.import_skybox", "Import skybox", selected_with<EnvironmentComponent>, &EditorActions::import_skybox_texture_asset);
    picker("script.assign", "Choose script", selected_with<ScriptComponent>, &EditorActions::assign_script);
}

void HistoryPlugin::register_editor(PluginRegistration& r) {
    r.add_operator({ .id_ = "edit.undo", .label_ = "Undo",
        .poll_ = [](const EditorContext& ctx) { return ctx.document().can_undo(); },
        .execute_ = [](const EditorContext& ctx) { return operator_result(ctx.document().undo()); },
        .icon_ = ICON_LC_UNDO_2,
        .context_label_ = [](const EditorContext& ctx) {
            const auto label = ctx.document().undo_label();
            return label.empty() ? "Undo" : "Undo " + std::string(label);
        } });
    r.add_operator({ .id_ = "edit.redo", .label_ = "Redo",
        .poll_ = [](const EditorContext& ctx) { return ctx.document().can_redo(); },
        .execute_ = [](const EditorContext& ctx) { return operator_result(ctx.document().redo()); },
        .icon_ = ICON_LC_REDO_2,
        .context_label_ = [](const EditorContext& ctx) {
            const auto label = ctx.document().redo_label();
            return label.empty() ? "Redo" : "Redo " + std::string(label);
        } });
    r.menu("Edit", "edit.undo");
    r.menu("Edit", "edit.redo");
    r.toolbar("edit.undo");
    r.toolbar("edit.redo");
    r.bind(ImGuiMod_Ctrl | ImGuiKey_Z, "edit.undo");
    r.bind(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z, "edit.redo");
}

void ScenePlugin::register_editor(PluginRegistration& r) {
    r.add_operator({ "scene.new", "New Scene", project_open, [](const EditorContext& ctx) {
        ctx.document().new_scene();
        return OperatorResult::Finished;
    } });
    r.add_operator({ "scene.open", "Open Scene...", project_open,
                     [this](const EditorContext&) { return operator_result(actions_.open_scene()); } });
    r.add_operator({ "scene.save", "Save Scene", editable_project_scene,
                     [this](const EditorContext&) { return operator_result(actions_.save_scene()); }, {}, {}, ICON_LC_SAVE });
    r.add_operator({ "scene.save_as", "Save Scene As...", editable_project_scene,
                     [this](const EditorContext&) { return operator_result(actions_.save_scene_as()); } });
    r.add_operator({ "scene.play", "Play", [](const EditorContext& ctx) { return ctx.session().can_edit_scene(); },
                     [this](const EditorContext&) { play_(); return OperatorResult::Finished; }, {}, {}, ICON_LC_PLAY });
    r.add_operator({ "scene.stop", "Stop", [](const EditorContext& ctx) { return ctx.session().playing(); },
                     [](const EditorContext& ctx) { ctx.session().end_play(); return OperatorResult::Finished; }, {}, {}, ICON_LC_SQUARE });

    r.toolbar("scene.save");
    r.toolbar("scene.play", ToolbarGroup::Center, ToolbarStyle::Positive);
    r.toolbar("scene.stop", ToolbarGroup::Center, ToolbarStyle::Destructive);
    r.menu("File", "scene.new", true);
    r.menu("File", "scene.open");
    r.menu("File", "scene.save");
    r.menu("File", "scene.save_as");
    r.menu("Scene", "scene.play");
    r.menu("Scene", "scene.stop");
    r.bind(ImGuiMod_Ctrl | ImGuiKey_N, "scene.new");
    r.bind(ImGuiMod_Ctrl | ImGuiKey_O, "scene.open");
    r.bind(ImGuiMod_Ctrl | ImGuiKey_S, "scene.save");
    r.bind(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S, "scene.save_as");
}

void ViewPlugin::register_editor(PluginRegistration& r) {
    r.add_operator({ "view.debug_lines", "Debug Lines", {}, [this](const EditorContext&) {
        show_debug_lines_ = !show_debug_lines_;
        return OperatorResult::Finished;
    }, [this](const EditorContext&) { return show_debug_lines_; } });
    r.menu("View", "view.debug_lines", true);
    r.add_operator({ "view.reset_layout", "Reset Layout", {}, [this](const EditorContext&) {
        workspace_.reset_layout();
        return OperatorResult::Finished;
    }, {}, {}, ICON_LC_LAYOUT_TEMPLATE });
    r.menu("View", "view.reset_layout", true);
    r.toolbar("view.reset_layout", ToolbarGroup::Right, ToolbarStyle::Label);

    const auto gizmo = [&](const char* id, const char* label, ImGuiKey key, GizmoOperation mode) {
        r.add_operator({ id, label, project_open, [this, mode](const EditorContext&) {
            viewport_.set_gizmo_operation(mode);
            return OperatorResult::Finished;
        }, [this, mode](const EditorContext&) { return viewport_.gizmo_operation() == mode; } });
        r.bind(key, id);
    };
    gizmo("viewport.select", "Select", ImGuiKey_Q, GizmoOperation::None);
    gizmo("viewport.translate", "Translate", ImGuiKey_W, GizmoOperation::Translate);
    gizmo("viewport.rotate", "Rotate", ImGuiKey_E, GizmoOperation::Rotate);
    gizmo("viewport.scale", "Scale", ImGuiKey_R, GizmoOperation::Scale);
}

} // namespace editor
