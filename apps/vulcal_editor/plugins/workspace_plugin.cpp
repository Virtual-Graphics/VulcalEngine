#include "vulcal_editor/plugins/workspace_plugin.h"

#include "vulcal_editor/core/editor_registry.h"
#include "vulcal_editor/ui/editor_style.h"
#include "vulcal_editor/ui/operator_ui.h"
#include "vulcal_editor/ui/ui_scope.h"

#include <IconsLucide.h>
#include <algorithm>
#include <imgui_internal.h>

namespace editor {
namespace {

using enum WorkspaceAction;

WorkspaceParams draft(const WorkspaceCatalog& catalog, const WorkspaceEntry& entry, WorkspaceAction action) {
    if (action == Rename) return { entry.id_, entry.name_ };
    if (action != New && action != Duplicate) return { entry.id_ };
    const auto base = action == Duplicate && entry.name_.size() <= 60 ? entry.name_ + " Copy" : "Workspace";
    auto name = base;
    for (int i = 2; !catalog.available(name); ++i) name = base + " " + std::to_string(i);
    return { entry.id_, name };
}

bool ready(const WorkspaceCatalog& catalog, WorkspaceAction action, const WorkspaceParams& p) {
    const auto* entry = catalog.find(p.id_.empty() ? catalog.active_ : p.id_);
    if (!entry) return false;
    switch (action) {
        case New:
        case Duplicate: return catalog.available(p.name_);
        case Rename: return p.name_ != entry->name_ && catalog.available(p.name_, entry->id_);
        case Switch: return entry->id_ != catalog.active_;
        case Delete: return entry->id_ != WorkspaceCatalog::builtin;
        default: return true;
    }
}

void properties(UILayout& ui, const WorkspaceCatalog& catalog, WorkspaceAction action, WorkspaceParams& p) {
    const auto* entry = catalog.find(p.id_.empty() ? catalog.active_ : p.id_);
    if (!entry) return ui.hint("Workspace no longer available.");
    if (action == Switch || (action == Delete && entry->id_ == WorkspaceCatalog::builtin)) {
        ui.label(action == Switch ? "Switch to" : "Select a workspace to delete");
        ImGui::SetNextItemWidth(-1);
        if (ImGui::BeginCombo("##workspace", entry->name_.c_str())) {
            ui::ScopeExit end{ [] { ImGui::EndCombo(); } };
            for (const auto& choice: catalog.entries_) {
                if (action == Delete && choice.id_ == WorkspaceCatalog::builtin) continue;
                const bool selected = choice.id_ == p.id_;
                if (ImGui::Selectable(choice.name_.c_str(), selected)) p.id_ = choice.id_;
                if (selected) ImGui::SetItemDefaultFocus();
            }
        }
    } else if (action == Reset || action == Delete) {
        ui.label(entry->name_);
        ui.hint(action == Reset ? "Restore the default layout, window visibility and plugin settings?"
                                : "Permanently delete this workspace and its plugin settings? Your scene will not change.");
    } else {
        ui.label("Workspace name");
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ui.input_text("##name", p.name_);
        if (!catalog.available(p.name_, action == Rename ? p.id_ : std::string{}))
            ui.hint("Use a unique name (1-80 bytes) without ## or leading or trailing spaces.");
        else if (action == New) ui.hint("Start with the default layout and plugin settings.");
        else if (action == Duplicate) ui.hint("Copy the layout and plugin settings from " + entry->name_ + ".");
    }
}

void switch_to(const EditorContext& ctx, const WorkspaceEntry& entry) {
    ctx.operators().execute("workspace.switch", ctx, WorkspaceParams{ entry.id_ });
}

void tab_menu(const EditorContext& ctx, const WorkspaceEntry& entry, bool active) {
    const auto& ops = ctx.operators();
    const auto item = [&](const char* id, bool allowed = true) {
        const auto* op = ops.find(id);
        if (!op) return false;
        const auto title = op->icon_ + "  " + op->label_ + "###" + op->id_;
        return ImGui::MenuItem(title.c_str(), nullptr, false, allowed && ops.poll(id, ctx));
    };
    const auto edit = [&](const char* id, WorkspaceAction action, bool allowed = true) {
        if (item(id, allowed)) ops.invoke(id, ctx, draft(ctx.workspace().catalog(), entry, action));
    };
    if (active) {
        if (item("workspace.save")) ops.invoke("workspace.save", ctx);
    } else if (item("workspace.switch")) switch_to(ctx, entry);
    edit("workspace.rename", Rename);
    edit("workspace.duplicate", Duplicate);
    ImGui::Separator();
    if (active && item("view.reset_layout")) ops.invoke("view.reset_layout", ctx);
    edit("workspace.reset", Reset);
    edit("workspace.delete", Delete, entry.id_ != WorkspaceCatalog::builtin);
}

void tab(const EditorContext& ctx, const WorkspaceEntry& entry, float width) {
    const bool active = entry.id_ == ctx.workspace().catalog().active_;
    ImGui::PushID(entry.id_.c_str());
    ui::ScopeExit pop{ [] { ImGui::PopID(); } };
    ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(active ? ImGuiCol_TabSelected : ImGuiCol_Tab));
    const bool clicked = ImGui::Button("##workspace", { width, ImGui::GetFrameHeight() });
    ImGui::PopStyleColor();
    const auto min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
    const auto size = ImGui::CalcTextSize(entry.name_.c_str());
    const auto pad = ImGui::GetStyle().FramePadding;
    const float x = min.x + std::max(pad.x, (width - size.x) * 0.5f);
    auto* draw = ImGui::GetWindowDrawList();
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(active || ImGui::IsItemHovered() ? ImGuiCol_Text : ImGuiCol_TextDisabled));
    ImGui::RenderTextEllipsis(draw, { x, min.y + pad.y }, { max.x - pad.x, max.y }, max.x - pad.x,
                              entry.name_.c_str(), nullptr, &size);
    ImGui::PopStyleColor();
    if (active) draw->AddRectFilled({ min.x, max.y - 2 }, max, ImGui::GetColorU32(ImGuiCol_CheckMark));
    if (clicked && !active) switch_to(ctx, entry);
    ImGui::SetItemTooltip("%s\nRight-click for workspace options", entry.name_.c_str());
    if (ImGui::BeginPopupContextItem("options")) {
        ui::ScopeExit end{ [] { ImGui::EndPopup(); } };
        tab_menu(ctx, entry, active);
    }
}

void workspace_bar(const EditorContext& ctx, float available) {
    const float unit = ImGui::GetFontSize(), gap = ImGui::GetStyle().ItemSpacing.x;
    const float button = ImGui::GetFrameHeight() + gap;
    const auto& catalog = ctx.workspace().catalog();
    const auto width = [unit](const WorkspaceEntry& e) {
        return std::min(12 * unit, ImGui::CalcTextSize(e.name_.c_str()).x + 1.6f * unit);
    };
    if (available < unit + 2 * button) return;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + unit);
    available -= unit + button; // Keep the add button reachable even with many tabs.
    float total = 0;
    for (const auto& entry: catalog.entries_) total += width(entry) + gap;
    if (total <= available) {
        for (const auto& entry: catalog.entries_) tab(ctx, entry, width(entry));
    } else {
        const auto& active = ctx.workspace().active();
        if (available > button + gap + 4 * unit) tab(ctx, active, std::min(width(active), available - button - gap));
        if (ui::icon_button(ICON_LC_CHEVRON_DOWN "###workspace.list")) ImGui::OpenPopup("workspaces");
        ImGui::SetItemTooltip("Switch workspace");
        if (ImGui::BeginPopup("workspaces")) {
            ui::ScopeExit end{ [] { ImGui::EndPopup(); } };
            for (const auto& entry: catalog.entries_)
                if (ImGui::MenuItem(entry.name_.c_str(), nullptr, entry.id_ == active.id_)) switch_to(ctx, entry);
        }
    }
    if (ui::icon_button(ICON_LC_PLUS "###workspace.add")) ImGui::OpenPopup("add_workspace");
    ImGui::SetItemTooltip("Add workspace");
    if (ImGui::BeginPopup("add_workspace")) {
        ui::ScopeExit end{ [] { ImGui::EndPopup(); } };
        const auto id = draw_operator_menu(ctx.operators(), ctx, "workspace.add", true);
        if (!id.empty()) ctx.operators().invoke(id, ctx);
    }
}

} // namespace

void WorkspacePlugin::register_editor(PluginRegistration& r) {
    using namespace vulcal::reflect;
    r.types().type<WorkspacePreferences>("workspace.preferences")
        .property("auto_save", &WorkspacePreferences::auto_save_, DisplayName{ "Auto Save Workspace" })
        .property("delay", &WorkspacePreferences::delay_, DisplayName{ "Save Delay (seconds)" }, Range{ 0.5, 30 }, Step{ 0.5 });
    r.preferences(preferences_, {
        .category_ = "Save & Load", .title_ = "Workspace", .icon_ = ICON_LC_SAVE,
        .description_ = "Save layout changes after a period of inactivity. Switching workspaces and exiting still save the layout. Scenes are never saved here.",
    }, [](const WorkspacePreferences& p) {
        if (!(p.delay_ >= 0.5f && p.delay_ <= 30)) throw std::invalid_argument("Invalid workspace save delay");
    });
    r.object_drawer<WorkspacePreferences>([](UILayout& ui, ValueRef draft) {
        ui.prop(draft, "auto_save");
        ui.enabled(draft.get<WorkspacePreferences>().auto_save_, [&](UILayout& row) { row.prop(draft, "delay"); });
    });
    const auto command = [&](WorkspaceAction action, const char* id, const char* title, const char* icon, const char* confirm) {
        r.add_operator<WorkspaceParams>({ .id_ = id, .label_ = std::string(title) + "...",
            .poll_ = [action](const EditorContext& ctx) {
                const auto& ws = ctx.workspace();
                return !ws.busy() && ((action != Delete && action != Switch) || ws.catalog().entries_.size() > 1);
            }, .execute_ = [action](const EditorContext& ctx, const WorkspaceParams& p) {
                ctx.workspace().request({ action, p.id_, p.name_ });
                return OperatorResult::Finished;
            }, .icon_ = icon, .invoke_ = action == Reset || action == Delete ? Invoke::Confirm : Invoke::PropertiesDialog,
            .prepare_ = [action](const EditorContext& ctx, WorkspaceParams& p) {
                p = draft(ctx.workspace().catalog(), ctx.workspace().active(), action);
                return true;
            }, .draw_ = [action](UILayout& ui, const EditorContext& ctx, WorkspaceParams& p) {
                properties(ui, ctx.workspace().catalog(), action, p);
            }, .ready_ = [action](const EditorContext& ctx, const WorkspaceParams& p) {
                return ready(ctx.workspace().catalog(), action, p);
            }, .dialog_title_ = title, .confirm_label_ = confirm });
    };
    command(New, "workspace.new", "New Workspace", ICON_LC_SQUARE_PLUS, "Create");
    command(Duplicate, "workspace.duplicate", "Duplicate Workspace", ICON_LC_COPY_PLUS, "Duplicate");
    command(Rename, "workspace.rename", "Rename Workspace", ICON_LC_PENCIL, "Rename");
    command(Switch, "workspace.switch", "Switch Workspace", ICON_LC_PANELS_TOP_LEFT, "Switch");
    command(Reset, "workspace.reset", "Reset Workspace", ICON_LC_ROTATE_CCW, "Reset");
    command(Delete, "workspace.delete", "Delete Workspace", ICON_LC_TRASH_2, "Delete");
    r.add_operator({ "workspace.save", "Save Workspace", [](const EditorContext& ctx) { return !ctx.workspace().busy(); },
        [](const EditorContext& ctx) {
            ctx.workspace().request({ Save });
            return OperatorResult::Finished;
        }, {}, "Save the current layout and plugin settings, not the scene.", ICON_LC_SAVE });
    r.menu("View", "workspace.switch", true);
    r.menu("View", "workspace.save");
    r.popup("workspace.add", "workspace.new");
    r.popup("workspace.add", "workspace.duplicate");
    r.frame_hooks({ .menu_bar_ = workspace_bar });
}

} // namespace editor
