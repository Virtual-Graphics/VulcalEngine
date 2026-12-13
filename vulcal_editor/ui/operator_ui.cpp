#include "vulcal_editor/ui/operator_ui.h"

#include "vulcal_editor/core/editor_registry.h"

#include <imgui_internal.h>

namespace editor {

std::string_view draw_operator_menu(const EditorRegistry& registry, const EditorContext& context,
                                    std::string_view name, bool popup) {
    std::string_view clicked;
    for (const auto& entry: registry.menus()) {
        if (entry.popup_ != popup || entry.menu_ != name) continue;
        const auto& op = *registry.find(entry.operator_id_);
        const auto chord = registry.shortcut(op.id_);
        bool enabled = false;
        bool checked = false;
        std::string failure;
        // A broken predicate must not unwind through an open menu or hierarchy traversal.
        try {
            checked = registry.checked(op.id_, context);
            enabled = registry.poll(op.id_, context);
        } catch (const std::exception& e) {
            failure = e.what();
        } catch (...) {
            failure = "Failed to query operator state";
        }
        if (entry.separator_before_) ImGui::Separator();
        const auto label = (op.icon_.empty() ? op.label_ : op.icon_ + " " + op.label_) + "###" + op.id_;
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
    for (const auto& menu: registry.main_menus()) {
        if (!ImGui::BeginMenu(menu.c_str())) continue;
        if (auto id = draw_operator_menu(registry, context, menu, false); !id.empty()) clicked = id;
        ImGui::EndMenu();
    }
    ImGui::Separator();
    ImGui::Text("%.1f FPS", ImGui::GetIO().Framerate);
    ImGui::EndMainMenuBar();
    return clicked;
}

std::string_view pressed_shortcut(const EditorRegistry& registry, bool camera_captured) {
    if (camera_captured || ImGui::GetIO().WantTextInput || ImGui::IsAnyItemActive() ||
        ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) return {};
    for (const auto& binding: registry.keymap()) {
        if (ImGui::Shortcut(binding.chord_, ImGuiInputFlags_RouteGlobal)) return binding.operator_id_;
    }
    return {};
}

} // namespace editor
