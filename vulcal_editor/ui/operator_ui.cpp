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
        const auto enabled = registry.poll(op.id_, context);
        const auto checked = registry.checked(op.id_, context);
        if (entry.separator_before_) ImGui::Separator();
        const auto label = (op.icon_.empty() ? op.label_ : op.icon_ + " " + op.label_) + "###" + op.id_;
        if (ImGui::MenuItem(label.c_str(), chord ? ImGui::GetKeyChordName(chord) : nullptr, checked, enabled)) clicked = op.id_;
        if (!op.description_.empty()) ImGui::SetItemTooltip("%s", op.description_.c_str());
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
