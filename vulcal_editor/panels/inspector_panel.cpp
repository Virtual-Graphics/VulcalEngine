#include "vulcal_editor/panels/inspector_panel.h"

#include "vulcal_editor/core/editor_registry.h"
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

EditInteraction interaction(SceneDocument& document, const UILayout& ui) {
    const auto& state = ui.edit_state();
    // Tab or a click can transfer focus between fields of the same component
    // without an inactive frame. Do not merge the two edits.
    if (state.began_) document.finish_interaction();
    return { "inspector", state.active_, state.cancelled_, {}, InspectorPlugin::id, state.contributors_ };
}

bool component_menu() {
    ImGui::OpenPopupOnItemClick("ComponentMenu");
    const auto size = ImGui::GetFrameHeight();
    const float x = ImGui::GetItemRectMax().x - size - ImGui::GetStyle().FramePadding.x;
    ImGui::SameLine();
    ImGui::SetCursorScreenPos({ x, ImGui::GetCursorScreenPos().y });
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{ 0, 0, 0, 0 });
    if (ui::icon_button(ICON_LC_ELLIPSIS "##options")) ImGui::OpenPopup("ComponentMenu");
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
        const bool remove = !binding.required_ && binding.supports_snapshot() && component_menu();
        if (remove && context.can_edit_scene()) {
            context.document().remove_component(entity, binding);
        } else if (expanded) {
            EditInteraction gesture{ .source_ = "inspector", .owner_ = InspectorPlugin::id };
            const auto draw = [&](reflect::ValueRef object) {
                UILayout layout(schema.registry(), actions);
                layout.properties(object);
                gesture = interaction(context.document(), layout);
                return layout.changed();
            };
            if (!context.can_edit_scene() || !binding.supports_snapshot()) {
                draw(*component);
                if (!binding.supports_snapshot()) ImGui::TextDisabled("Read-only: no component snapshot policy.");
            } else {
                context.document().edit_component(entity, binding, draw, gesture);
            }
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
        if (ImGui::MenuItem(label.c_str(), nullptr, false, !attached && !occupied && binding.supports_snapshot() && context.can_edit_scene())) {
            context.document().add_component(entity, binding);
        }
        if (!binding.supports_snapshot() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip("No component snapshot policy.");
        } else if ((attached || occupied) && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip("%s", attached ? "Entity already has this component." : "Only one per scene is currently supported.");
        }
        ImGui::PopID();
    }
    ImGui::EndPopup();
}

void draw_identity(UILayout& ui, const EditorContext& context) {
    const auto entity = context.target_entity();
    if (!entity) {
        ui.hint(ICON_LC_MOUSE_POINTER_2 "  Select an entity in Hierarchy to edit its components.");
        return;
    }
    const auto id = entity.get_component<scene::IDComponent>().id_.to_string();
    ImGui::PushID(id.c_str());
    ui::ScopeExit pop{ [] { ImGui::PopID(); } };
    auto tag = entity.get_component<scene::TagComponent>();
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_CheckMark), ICON_LC_BOX);
    ImGui::SameLine();
    ui.input_text("##name", tag.name_);
    if (context.session().can_edit_scene()) context.document().set_component(entity, std::move(tag), interaction(context.document(), ui));
    ImGui::SetItemTooltip("Entity name");
    ImGui::TextDisabled(ICON_LC_HASH "  %s", id.c_str());
    ImGui::SetItemTooltip("Entity UUID");
}

} // namespace

void InspectorPlugin::register_editor(PluginRegistration& r) {
    r.window({ .id_ = "inspector", .title_ = "Inspector", .dock_ = DockArea::Right,
               .icon_ = ICON_LC_SLIDERS_HORIZONTAL, .read_only_on_play_ = true, .legacy_name_ = "Inspector" });
    r.panel({ "inspector.identity", "inspector", Region::Header, draw_identity });
    const auto selected = [](const EditorContext& context) { return static_cast<bool>(context.target_entity()); };
    r.panel({ .id_ = "inspector.components", .window_ = "inspector", .region_ = Region::Content,
        .draw_ = [](UILayout& ui, const EditorContext& context) {
            const auto entity = context.target_entity();
            const auto id = entity.get_component<scene::IDComponent>().id_.to_string();
            ImGui::PushID(id.c_str());
            ui::ScopeExit pop{ [] { ImGui::PopID(); } };
            draw_components(context.session(), entity, ui.actions());
        }, .poll_ = selected });
    r.panel({ .id_ = "inspector.add", .window_ = "inspector", .region_ = Region::Footer,
        .draw_ = [](UILayout&, const EditorContext& context) { add_component_menu(context.session(), context.target_entity()); },
        .poll_ = selected });
}

} // namespace editor
