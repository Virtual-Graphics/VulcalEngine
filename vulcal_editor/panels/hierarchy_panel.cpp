#include "vulcal_editor/panels/hierarchy_panel.h"

#include "vulcal_editor/core/editor_context.h"
#include "vulcal_editor/core/editor_registry.h"
#include "vulcal_editor/ui/editor_style.h"
#include "vulcal_editor/ui/operator_ui.h"
#include "vulcal_editor/ui/ui_layout.h"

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

void draw_hierarchy(UILayout& ui, const EditorContext& context) {
    auto& session = context.session();
    auto& requests = ui.actions();
    const auto& registry = requests.registry();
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
        if (ImGui::BeginPopupContextItem("EntityMenu")) {
            requests.defer(draw_operator_menu(registry, EditorContext(session, entity), "hierarchy.entity", true), entity);
            ImGui::EndPopup();
        }
        ImGui::PopID();
    });
}

void handle_background(UILayout& ui, const EditorContext& context) {
    auto& session = context.session();
    auto& requests = ui.actions();
    if (ImGui::BeginPopupContextWindow("CreateEntityMenu", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {
        const vulcal::scene::Entity blank{};
        requests.defer(draw_operator_menu(requests.registry(), EditorContext(session, blank), "hierarchy.blank", true), blank);
        ImGui::EndPopup();
    }
    if (!ImGui::IsAnyItemHovered() && ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) session.select({});
}

} // namespace

void HierarchyPlugin::register_editor(PluginRegistration& r) {
    r.window({ .id_ = "hierarchy", .title_ = "Hierarchy", .dock_ = DockArea::Left,
               .icon_ = ICON_LC_LAYERS, .legacy_name_ = "Hierarchy", .background_ = handle_background });
    r.panel({ "hierarchy.entities", "hierarchy", Region::Content, draw_hierarchy });
}

} // namespace editor
