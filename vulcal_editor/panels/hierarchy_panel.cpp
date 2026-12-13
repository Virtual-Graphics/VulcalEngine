#include "vulcal_editor/panels/hierarchy_panel.h"

#include "vulcal_editor/core/editor_context.h"
#include "vulcal_editor/core/editor_registry.h"
#include "vulcal_editor/ui/editor_style.h"
#include "vulcal_editor/ui/operator_ui.h"

#include <IconsLucide.h>
#include <imgui.h>

namespace editor {
namespace {

const char* entity_icon(vulcal::scene::Entity entity) {
    using namespace vulcal::scene;
    if (entity.has_component<CameraComponent>()) return ui::component_icon(typeid(CameraComponent));
    if (entity.has_component<LightComponent>()) return ui::component_icon(typeid(LightComponent));
    if (entity.has_component<EnvironmentComponent>()) return ui::component_icon(typeid(EnvironmentComponent));
    if (entity.has_component<SpriteRendererComponent>()) return ui::component_icon(typeid(SpriteRendererComponent));
    return ICON_LC_BOX;
}

} // namespace

void HierarchyPanel::draw(EditorSession& session, const EditorRegistry& registry, bool& open) const {
    if (!open) return;
    std::string_view pending;
    std::optional<vulcal::scene::Entity> target;
    if (ImGui::Begin("Hierarchy", &open)) {
        bool over_entity = false;
        const auto selected = session.selected_entity();
        session.scene().each<vulcal::scene::TagComponent>([&](vulcal::scene::Entity entity, const auto& tag) {
            const auto id = entity.get_component<vulcal::scene::IDComponent>().id_.to_string();
            ImGui::PushID(id.c_str());
            // A fixed hidden ID keeps duplicate names and names containing ## independent.
            auto position = ImGui::GetCursorScreenPos();
            if (ImGui::Selectable("##entity", entity == selected, 0, { 0, ImGui::GetFrameHeight() })) session.select(entity);
            position.y += ImGui::GetStyle().FramePadding.y;
            auto* draw = ImGui::GetWindowDrawList();
            draw->AddText(position, ImGui::GetColorU32(entity == selected ? ImGuiCol_Text : ImGuiCol_CheckMark), entity_icon(entity));
            position.x += ImGui::GetFontSize() + ImGui::GetStyle().ItemSpacing.x;
            draw->AddText(position, ImGui::GetColorU32(ImGuiCol_Text), tag.name_.c_str());
            over_entity |= ImGui::IsItemHovered();
            if (ImGui::BeginPopupContextItem("EntityMenu")) {
                target = entity;
                pending = draw_operator_menu(registry, EditorContext(session, target), "hierarchy.entity", true);
                ImGui::EndPopup();
            }
            ImGui::PopID();
        });
        if (ImGui::BeginPopupContextWindow("CreateEntityMenu", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {
            target = vulcal::scene::Entity{};
            pending = draw_operator_menu(registry, EditorContext(session, target), "hierarchy.blank", true);
            ImGui::EndPopup();
        }
        if (!over_entity && ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) session.select({});
    }
    ImGui::End();
    // Finish traversal and close ImGui scopes before any structural edit or exception.
    if (!pending.empty()) registry.execute(pending, EditorContext(session, target));
}

} // namespace editor
