#include "vulcal_editor/panels/inspector_panel.h"

#include "vulcal_editor/ui/operator_ui.h"
#include "vulcal_editor/ui/ui_layout.h"
#include "vulcal_editor/ui/ui_scope.h"
#include "vulcal_editor/core/editor_session.h"

#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>
#include <utility>

namespace editor {
namespace {
using namespace vulcal;

void draw_components(EditorSession& context, scene::Entity entity, UIActions& actions) {
    const auto& schema = context.schema();
    const auto& registry = context.scene().registry();
    for (const auto& binding: schema.components()) {
        const auto component = binding.find_(registry, entity.handle());
        if (!component) continue;
        const auto& attributes = schema.registry().get(binding.type_).attributes();
        if (attributes.has<reflect::Hidden>()) continue;
        const auto label = property_label(binding.key_, attributes);
        ImGui::PushID(binding.key_.c_str());
        ui::ScopeExit pop{ [] { ImGui::PopID(); } };
        const bool expanded = ImGui::CollapsingHeader(label.c_str(), ImGuiTreeNodeFlags_DefaultOpen);
        bool remove = false;
        if (!binding.required_ && ImGui::BeginPopupContextItem("ComponentMenu")) {
            remove = ImGui::MenuItem("Remove Component");
            ImGui::EndPopup();
        }
        if (remove && !context.playing()) {
            context.document().remove_component(entity, binding);
        } else if (expanded) {
            const auto draw = [&](reflect::ValueRef object) {
                UILayout layout(schema.registry(), actions);
                layout.properties(object);
                return layout.changed();
            };
            if (context.playing()) draw(*component);
            else context.document().edit_component(entity, binding, draw);
        }
    }
}

void add_component_menu(EditorSession& context, scene::Entity entity) {
    ImGui::TextDisabled("Right-click optional component headers to remove.");
    if (ImGui::Button("Add Component")) ImGui::OpenPopup("AddComponentMenu");
    if (!ImGui::BeginPopup("AddComponentMenu")) return;
    const auto& schema = context.schema();
    for (const auto& binding: schema.components()) {
        if (binding.required_) continue;
        const auto& attributes = schema.registry().get(binding.type_).attributes();
        if (attributes.has<reflect::Hidden>()) continue;
        const auto label = property_label(binding.key_, attributes);
        const bool attached = binding.find_(context.scene().registry(), entity.handle()).has_value();
        const bool occupied = context.document().component_occupied(binding);
        ImGui::PushID(binding.key_.c_str());
        if (ImGui::MenuItem(label.c_str(), nullptr, false, !attached && !occupied && !context.playing())) {
            context.document().add_component(entity, binding);
        }
        if ((attached || occupied) && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip("%s", attached ? "Entity already has this component." : "Only one per scene is currently supported.");
        }
        ImGui::PopID();
    }
    ImGui::EndPopup();
}

} // namespace

void InspectorPanel::draw(EditorSession& context, const EditorRegistry& registry, bool& open) const {
    if (!open) return;
    const auto entity = context.selected_entity();
    UIActions requests(registry, EditorContext(context, entity));
    {
        const bool visible = ImGui::Begin("Inspector", &open);
        ui::ScopeExit end{ [] { ImGui::End(); } };
        if (!visible) return;
        if (entity) {
            ImGui::BeginDisabled(context.playing());
            const auto id = entity.get_component<scene::IDComponent>().id_.to_string();
            ImGui::PushID(id.c_str());
            ui::ScopeExit restore{ [] { ImGui::PopID(); ImGui::EndDisabled(); } };
            auto tag = entity.get_component<scene::TagComponent>();
            if (ImGui::InputText("Name", &tag.name_)) context.document().set_component(entity, std::move(tag));
            ImGui::TextDisabled("UUID: %s", id.c_str());
            draw_components(context, entity, requests);
            add_component_menu(context, entity);
        } else {
            ImGui::TextDisabled("Select an entity in Hierarchy.");
        }
    }
    requests.execute_pending();
}

} // namespace editor
