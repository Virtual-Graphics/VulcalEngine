#include "vulcal_editor/plugins/builtin_plugins.h"

#include "vulcal_editor/core/editor_context.h"
#include "vulcal_editor/core/editor_registry.h"

#include <IconsLucide.h>

namespace editor {
namespace {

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
    r.add_operator({ "view.reset_layout", "Reset Layout", {}, [this](const EditorContext&) {
        workspace_.reset_layout();
        return OperatorResult::Finished;
    }, {}, {}, ICON_LC_LAYOUT_TEMPLATE });
    r.menu("View", "view.reset_layout", true);
    r.toolbar("view.reset_layout", ToolbarGroup::Right, ToolbarStyle::Label);
}

} // namespace editor
