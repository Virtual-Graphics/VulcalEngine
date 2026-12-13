#include "vulcal_editor/plugins/builtin_plugins.h"

#include "vulcal_editor/core/editor_context.h"
#include "vulcal_editor/core/editor_registry.h"
#include "vulcal_editor/panels/viewport_panel.h"

#include <IconsLucide.h>

namespace editor {
namespace {

bool editing(const EditorContext& ctx) { return !ctx.session().playing(); }
bool project_open(const EditorContext& ctx) { return editing(ctx) && ctx.session().has_project(); }
OperatorResult operator_result(bool accepted) { return accepted ? OperatorResult::Finished : OperatorResult::Cancelled; }

} // namespace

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
