#include "vulcal_editor/panels/inspector_panel.h"

#include "vulcal_editor/core/editor_session.h"
#include "vulcal_editor/ui/editor_style.h"
#include "vulcal_editor/ui/operator_ui.h"
#include "vulcal_editor/ui/ui_layout.h"
#include "vulcal_editor/ui/ui_scope.h"

#include <IconsLucide.h>
#include <imgui.h>
#include <utility>

namespace editor {
namespace {
using namespace vulcal;

std::string component_title(const scene::ComponentBinding& binding, const reflect::Attributes& attributes) {
    return std::string(ui::component_icon(binding.type_)) + "  " + property_label(binding.key_, attributes) + "###component";
}

bool component_menu() {
    ImGui::OpenPopupOnItemClick("ComponentMenu");
    const auto size = ImGui::GetFrameHeight();
    const float x = ImGui::GetItemRectMax().x - size - ImGui::GetStyle().FramePadding.x;
    ImGui::SameLine();
    ImGui::SetCursorScreenPos({ x, ImGui::GetCursorScreenPos().y });
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{ 0, 0, 0, 0 });
    if (ImGui::Button(ICON_LC_ELLIPSIS "##options", { size, size })) ImGui::OpenPopup("ComponentMenu");
    ImGui::PopStyleColor();
    ImGui::SetItemTooltip("Component options");
    if (!ImGui::BeginPopup("ComponentMenu")) return false;
    const bool remove = ImGui::MenuItem(ICON_LC_TRASH_2 "  Remove Component");
    ImGui::EndPopup();
    return remove;
}

void draw_components(EditorSession& context, scene::Entity entity, UIActions& actions) {
    const auto& schema = context.schema();
    const auto& registry = context.scene().registry();
    for (const auto& binding: schema.components()) {
        const auto component = binding.find_(registry, entity.handle());
        if (!component) continue;
        const auto& attributes = schema.registry().get(binding.type_).attributes();
        if (attributes.has<reflect::Hidden>()) continue;
        const auto label = component_title(binding, attributes);
        ImGui::PushID(binding.key_.c_str());
        ui::ScopeExit pop{ [] { ImGui::PopID(); } };
        ImGui::PushStyleColor(ImGuiCol_Header, ImGui::GetStyleColorVec4(ImGuiCol_Button));
        const bool expanded = ImGui::CollapsingHeader(label.c_str(), ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_AllowOverlap);
        ImGui::PopStyleColor();
        const bool remove = !binding.required_ && component_menu();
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
    ImGui::Spacing();
    if (ImGui::Button(ICON_LC_PLUS "  Add Component", { -1, 0 })) ImGui::OpenPopup("AddComponentMenu");
    if (!ImGui::BeginPopup("AddComponentMenu")) return;
    const auto& schema = context.schema();
    for (const auto& binding: schema.components()) {
        if (binding.required_) continue;
        const auto& attributes = schema.registry().get(binding.type_).attributes();
        if (attributes.has<reflect::Hidden>()) continue;
        const auto label = component_title(binding, attributes);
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
            UILayout layout;
            layout.enabled(!context.playing(), [&](UILayout& ui) {
                const auto id = entity.get_component<scene::IDComponent>().id_.to_string();
                ImGui::PushID(id.c_str());
                ui::ScopeExit pop{ [] { ImGui::PopID(); } };
                auto tag = entity.get_component<scene::TagComponent>();
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_CheckMark), ICON_LC_BOX);
                ImGui::SameLine();
                if (ui.input_text("##name", tag.name_)) context.document().set_component(entity, std::move(tag));
                ImGui::SetItemTooltip("Entity name");
                ImGui::TextDisabled(ICON_LC_HASH "  %s", id.c_str());
                ImGui::SetItemTooltip("Entity UUID");
                draw_components(context, entity, requests);
                add_component_menu(context, entity);
            });
        } else {
            UILayout layout;
            layout.hint(ICON_LC_MOUSE_POINTER_2 "  Select an entity in Hierarchy to edit its components.");
        }
    }
    requests.execute_pending();
}

} // namespace editor
