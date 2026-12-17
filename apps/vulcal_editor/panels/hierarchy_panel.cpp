#include "vulcal_editor/panels/hierarchy_panel.h"

#include "asset/builtin_meshes.h"
#include "vulcal_editor/editor_context.h"

#include <imgui.h>
#include <optional>
#include <utility>

namespace editor {
namespace {

constexpr const char* entity_drag_payload = "VULCAL_HIERARCHY_ENTITY";

struct PendingActions {
    vulcal::scene::Entity delete_entity;
    bool create_entity = false;
    std::optional<vulcal::asset::BuiltinMeshType> create_primitive;
    vulcal::scene::Entity create_parent;
    std::optional<std::pair<vulcal::scene::Entity, vulcal::scene::Entity>> reparent;
    bool over_entity = false;
};

void draw_create_menu_items(PendingActions& pending, vulcal::scene::Entity parent, bool enabled) {
    if (ImGui::MenuItem("Create Empty", nullptr, false, enabled)) {
        pending.create_entity = true;
        pending.create_parent = parent;
    }
    if (ImGui::BeginMenu("3D Object", enabled)) {
        for (const auto type: vulcal::asset::kBuiltinMeshTypes) {
            const auto name = vulcal::asset::builtin_mesh_name(type);
            if (ImGui::MenuItem(name.data())) {
                pending.create_primitive = type;
                pending.create_parent    = parent;
            }
        }
        ImGui::EndMenu();
    }
}

void draw_entity_node(EditorContext& context, vulcal::scene::Entity entity, vulcal::scene::Entity selected,
                      PendingActions& pending) {
    const auto& tag     = entity.get_component<vulcal::scene::TagComponent>();
    const auto id       = entity.get_component<vulcal::scene::IDComponent>().id_;
    const auto id_text  = id.to_string();
    const auto children = entity.children();

    ImGui::PushID(id_text.c_str());

    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_FramePadding |
                               ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick |
                               ImGuiTreeNodeFlags_DefaultOpen;
    if (entity == selected) flags |= ImGuiTreeNodeFlags_Selected;
    if (children.empty()) flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;

    // A fixed hidden ID keeps duplicate names and names containing ## independent.
    const auto& style = ImGui::GetStyle();
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2{ style.FramePadding.x, style.FramePadding.y + 2.0f });
    const bool opened = ImGui::TreeNodeEx("##entity", flags);
    ImGui::PopStyleVar();
    if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) context.select(entity);

    const auto rect_min = ImGui::GetItemRectMin();
    const auto rect_max = ImGui::GetItemRectMax();
    const float text_x  = rect_min.x + ImGui::GetTreeNodeToLabelSpacing();
    const float text_y  = rect_min.y + (rect_max.y - rect_min.y - ImGui::GetTextLineHeight()) * 0.5f;
    ImGui::GetWindowDrawList()->AddText(ImVec2{ text_x, text_y }, ImGui::GetColorU32(ImGuiCol_Text), tag.name_.c_str());
    pending.over_entity |= ImGui::IsItemHovered();

    if (!context.playing() && ImGui::BeginDragDropSource()) {
        const auto raw_id = id.value();
        ImGui::SetDragDropPayload(entity_drag_payload, &raw_id, sizeof(raw_id));
        ImGui::TextUnformatted(tag.name_.c_str());
        ImGui::EndDragDropSource();
    }

    if (!context.playing() && ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(entity_drag_payload)) {
            const auto dragged_id = *static_cast<const std::uint64_t*>(payload->Data);
            if (const auto dragged = context.scene().find_by_id(base::UUID{ dragged_id })) {
                if (dragged != entity && !context.scene().is_ancestor_of(dragged, entity)) {
                    pending.reparent = std::pair{ dragged, entity };
                }
            }
        }
        ImGui::EndDragDropTarget();
    }

    if (ImGui::BeginPopupContextItem("EntityMenu")) {
        if (ImGui::MenuItem("Delete Entity", nullptr, false, !context.playing())) {
            pending.delete_entity = entity;
        }
        if (ImGui::BeginMenu("Create Child", !context.playing())) {
            draw_create_menu_items(pending, entity, !context.playing());
            ImGui::EndMenu();
        }
        if (entity.parent() && ImGui::MenuItem("Unparent", nullptr, false, !context.playing())) {
            pending.reparent = std::pair{ entity, vulcal::scene::Entity{} };
        }
        ImGui::EndPopup();
    }

    if (opened && !children.empty()) {
        for (const auto child: children) {
            draw_entity_node(context, child, selected, pending);
        }
        ImGui::TreePop();
    }

    ImGui::PopID();
}

} // namespace

void HierarchyPanel::draw(EditorContext& context, bool& open) const {
    if (!open) return;
    if (ImGui::Begin("Hierarchy", &open)) {
        PendingActions pending;
        const auto selected = context.selected_entity();

        for (const auto root: context.scene().root_entities()) {
            draw_entity_node(context, root, selected, pending);
        }

        // Empty space drop target is only active during drag-and-drop so it never
        // blocks blank-area clicks or the window context menu.
        if (!context.playing() && ImGui::GetDragDropPayload() != nullptr) {
            const auto remaining = ImGui::GetContentRegionAvail();
            if (remaining.y > 0.0f) {
                ImGui::InvisibleButton("##HierarchyRootDrop", ImVec2{ remaining.x > 1.0f ? remaining.x : 1.0f, remaining.y });
                if (ImGui::BeginDragDropTarget()) {
                    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(entity_drag_payload)) {
                        const auto dragged_id = *static_cast<const std::uint64_t*>(payload->Data);
                        if (const auto dragged = context.scene().find_by_id(base::UUID{ dragged_id })) {
                            pending.reparent = std::pair{ dragged, vulcal::scene::Entity{} };
                        }
                    }
                    ImGui::EndDragDropTarget();
                }
            }
        }

        if (ImGui::BeginPopupContextWindow("CreateEntityMenu",
                                           ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {
            draw_create_menu_items(pending, {}, !context.playing());
            ImGui::EndPopup();
        }
        if (!pending.over_entity && ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            context.select({});
        }
        // Registry storage is never mutated while the hierarchy is being traversed.
        if (pending.reparent) context.set_parent(pending.reparent->first, pending.reparent->second);
        if (pending.delete_entity) context.destroy_entity(pending.delete_entity);
        if (pending.create_entity) context.create_entity(pending.create_parent);
        if (pending.create_primitive) context.create_primitive(*pending.create_primitive, pending.create_parent);
    }
    ImGui::End();
}

} // namespace editor
