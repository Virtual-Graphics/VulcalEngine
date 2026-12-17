#include "vulcal_editor/panels/inspector_panel.h"

#include "vulcal_editor/editor_actions.h"
#include "vulcal_editor/editor_context.h"

#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>
#include <utility>

namespace editor {
namespace {
using namespace vulcal;

void draw_components(EditorContext& context, scene::Entity entity, const PropertyEditor& properties, InspectorActions& actions) {
    const auto& schema = context.schema();
    const auto& registry = context.scene().registry();
    for (const auto& binding: schema.components()) {
        const auto component = binding.find_(registry, entity.handle());
        if (!component) continue;
        const auto& attributes = schema.registry().get(binding.type_).attributes();
        if (attributes.has<reflect::Hidden>()) continue;
        const auto label = inspector_label(binding.key_, attributes);
        ImGui::PushID(binding.key_.c_str());
        const bool expanded = ImGui::CollapsingHeader(label.c_str(), ImGuiTreeNodeFlags_DefaultOpen);
        bool remove = false;
        if (!binding.required_ && ImGui::BeginPopupContextItem("ComponentMenu")) {
            remove = ImGui::MenuItem("Remove Component");
            ImGui::EndPopup();
        }
        if (remove && !context.playing()) {
            context.remove_component(entity, binding);
        } else if (expanded) {
            const auto draw = [&](reflect::ValueRef object) { return properties.draw(schema.registry(), object, actions); };
            if (context.playing()) draw(*component);
            else context.edit_component(entity, binding, draw);
        }
        ImGui::PopID();
    }
}

void add_component_menu(EditorContext& context, scene::Entity entity) {
    ImGui::TextDisabled("Right-click optional component headers to remove.");
    if (ImGui::Button("Add Component")) ImGui::OpenPopup("AddComponentMenu");
    if (!ImGui::BeginPopup("AddComponentMenu")) return;
    const auto& schema = context.schema();
    for (const auto& binding: schema.components()) {
        if (binding.required_) continue;
        const auto& attributes = schema.registry().get(binding.type_).attributes();
        if (attributes.has<reflect::Hidden>()) continue;
        const auto label = inspector_label(binding.key_, attributes);
        const bool attached = binding.find_(context.scene().registry(), entity.handle()).has_value();
        const bool occupied = context.component_occupied(binding);
        ImGui::PushID(binding.key_.c_str());
        if (ImGui::MenuItem(label.c_str(), nullptr, false, !attached && !occupied && !context.playing())) {
            context.add_component(entity, binding);
        }
        if ((attached || occupied) && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip("%s", attached ? "Entity already has this component." : "Only one per scene is currently supported.");
        }
        ImGui::PopID();
    }
    ImGui::EndPopup();
}

} // namespace

InspectorPanel::InspectorPanel() { register_builtin_drawers(properties_); }

void InspectorPanel::draw(EditorContext& context, bool& open, EditorActions* actions) const {
    if (!open) return;
    InspectorActions requests{ context.has_project() && actions && !context.playing() };
    if (ImGui::Begin("Inspector", &open)) {
        if (const auto entity = context.selected_entity()) {
            ImGui::BeginDisabled(context.playing());
            const auto id = entity.get_component<scene::IDComponent>().id_.to_string();
            ImGui::PushID(id.c_str());
            auto tag = entity.get_component<scene::TagComponent>();
            if (ImGui::InputText("Name", &tag.name_)) context.set_component(entity, std::move(tag));
            ImGui::TextDisabled("UUID: %s", id.c_str());
            draw_components(context, entity, properties_, requests);
            add_component_menu(context, entity);
            ImGui::PopID();
            ImGui::EndDisabled();
        } else {
            ImGui::TextDisabled("Select an entity in Hierarchy.");
        }
    }
    ImGui::End();
    if (requests.can_import_) {
        if (requests.pending_) actions->run_guarded([&] { (actions->*requests.pending_)(); });
        if (requests.pending_action_) actions->run_guarded([&] { requests.pending_action_(*actions); });
    }
}

} // namespace editor
