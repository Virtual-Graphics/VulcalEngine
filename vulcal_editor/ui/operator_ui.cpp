#include "vulcal_editor/ui/operator_ui.h"

#include "vulcal_editor/core/editor_registry.h"
#include "vulcal_editor/ui/editor_style.h"
#include "vulcal_editor/ui/ui_scope.h"

#include "base/path_utils.h"
#include <IconsLucide.h>
#include <imgui_internal.h>
#include <utility>

namespace editor {

// Keep a failed plugin predicate local to its control, menu item or search result.
OperatorState operator_state(const EditorRegistry& registry, const EditorContext& context, const OperatorInfo& op) {
    try {
        return { registry.poll(op.id_, context), registry.checked(op.id_, context), registry.label(op.id_, context), {} };
    } catch (const std::exception& e) {
        return { false, false, op.label_, e.what() };
    } catch (...) {
        return { false, false, op.label_, "Failed to query operator state" };
    }
}

bool UIActions::button(std::string_view id, bool icon_only, OperatorPreset preset) {
    const auto* op = registry_.find(id);
    if (!op) return false;
    const auto [enabled, checked, title, failure] = operator_state(registry_, context_, *op);
    auto label = op->icon_.empty() ? op->label_ : icon_only ? op->icon_ : op->icon_ + " " + op->label_;
    label += "###" + op->id_;
    ImGui::BeginDisabled(!enabled);
    if (checked) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
    const bool clicked = icon_only && !op->icon_.empty() ? ui::icon_button(label.c_str()) : ImGui::Button(label.c_str());
    if (clicked) {
        pending_ = op->id_;
        preset_ = std::move(preset);
        target_.reset();
    }
    if (checked) ImGui::PopStyleColor();
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled)) {
        std::string text = title;
        if (const auto chord = registry_.shortcut(id)) text += std::string("  ") + ImGui::GetKeyChordName(chord);
        if (!op->description_.empty()) text += "\n" + op->description_;
        if (!failure.empty()) text += "\n" + failure;
        ImGui::SetTooltip("%s", text.c_str());
    }
    return clicked;
}

void UIActions::defer(std::string_view id, vulcal::scene::Entity target) {
    if (id.empty()) return;
    pending_ = id;
    preset_ = {};
    target_ = target;
}

void UIActions::execute_pending() {
    if (pending_.empty()) return;
    const auto target = std::exchange(target_, {});
    const auto id = std::exchange(pending_, {});
    if (auto preset = std::exchange(preset_, {})) preset(registry_, id, context_);
    else registry_.invoke(id, target ? EditorContext(context_.session(), target) : context_);
}

std::string_view draw_operator_menu(const EditorRegistry& registry, const EditorContext& context,
                                    std::string_view name, bool popup) {
    std::string_view clicked;
    for (const auto& entry: registry.menus()) {
        if (entry.popup_ != popup || entry.menu_ != name) continue;
        const auto& op = *registry.find(entry.operator_id_);
        const auto chord = registry.shortcut(op.id_);
        const auto [enabled, checked, title, failure] = operator_state(registry, context, op);
        if (entry.separator_before_) ImGui::Separator();
        const auto label = (op.icon_.empty() ? title : op.icon_ + " " + title) + "###" + op.id_;
        if (ImGui::MenuItem(label.c_str(), chord ? ImGui::GetKeyChordName(chord) : nullptr, checked, enabled)) clicked = op.id_;
        if (!failure.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip("%s", failure.c_str());
        } else if (!op.description_.empty()) {
            ImGui::SetItemTooltip("%s", op.description_.c_str());
        }
    }
    return clicked;
}

std::string_view draw_main_menu(const EditorRegistry& registry, const EditorContext& context) {
    std::string_view clicked;
    if (!ImGui::BeginMainMenuBar()) return {};
    ui::ScopeExit end{ [] { ImGui::EndMainMenuBar(); } };
    for (const auto& menu: registry.main_menus()) {
        if (!ImGui::BeginMenu(menu.c_str())) continue;
        if (auto id = draw_operator_menu(registry, context, menu, false); !id.empty()) clicked = id;
        ImGui::EndMenu();
    }
    auto& session = context.session();
    std::string title;
    const float right = ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x;
    if (session.has_scene()) {
        title = session.has_project() ? ICON_LC_FOLDER "  " + session.project_info().name + "   " ICON_LC_CHEVRON_RIGHT "   " : "";
        title += ICON_LC_FILE_BOX "  " + base::path_to_utf8(context.document().suggested_scene_name());
        if (context.document().scene_dirty()) title += " *";
    }
    const float x = right - ImGui::CalcTextSize(title.c_str()).x;
    const float unit = ImGui::GetFontSize();
    registry.draw_menu_bar_items(x > ImGui::GetCursorPosX() + 12 * unit ? x - unit : right);
    if (!title.empty() && x > ImGui::GetCursorPosX() + unit) {
        ImGui::SetCursorPosX(x);
        ImGui::TextDisabled("%s", title.c_str());
    }
    return clicked;
}

std::string_view pressed_shortcut(const EditorRegistry& registry, bool camera_captured) {
    if (camera_captured || !registry.pending_operator().empty() || ImGui::GetIO().WantTextInput || ImGui::IsAnyItemActive() ||
        ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) return {};
    for (const auto& binding: registry.keymap()) {
        if (ImGui::Shortcut(binding.chord_, ImGuiInputFlags_RouteGlobal)) return binding.operator_id_;
    }
    return {};
}

} // namespace editor
