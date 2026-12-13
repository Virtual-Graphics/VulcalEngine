#include "vulcal_editor/plugins/entity_plugin.h"

#include "vulcal_editor/core/editor_context.h"
#include "vulcal_editor/core/editor_registry.h"

#include <IconsLucide.h>

namespace editor {

void EntityPlugin::register_editor(PluginRegistration& registration) {
    registration.add_operator<CreateEntityParams>({ .id_ = "entity.create", .label_ = "Create Entity",
        .execute_ = [](const EditorContext& ctx, const CreateEntityParams& p) {
            const auto entity = ctx.document().create_entity();
            if (!p.name_.empty()) ctx.document().set_component(entity, vulcal::scene::TagComponent{ p.name_ });
            return OperatorResult::Finished;
        }, .icon_ = ICON_LC_PLUS, .transaction_ = TransactionPolicy::Scene });
    registration.toolbar("entity.create", ToolbarGroup::Left, ToolbarStyle::Label);
    registration.add_operator({ .id_ = "entity.delete", .label_ = "Delete Entity",
        .poll_ = [](const EditorContext& ctx) { return static_cast<bool>(ctx.target_entity()); },
        .execute_ = [](const EditorContext& ctx) {
            ctx.document().destroy_entity(ctx.target_entity());
            return OperatorResult::Finished;
        }, .transaction_ = TransactionPolicy::Scene });
    registration.add_operator({ .id_ = "entity.duplicate", .label_ = "Duplicate Entity",
        .poll_ = [](const EditorContext& ctx) {
            const auto target = ctx.target_entity();
            return target && !target.has_component<vulcal::scene::EnvironmentComponent>();
        },
        .execute_ = [](const EditorContext& ctx) {
            ctx.document().duplicate_entity(ctx.target_entity());
            return OperatorResult::Finished;
        }, .transaction_ = TransactionPolicy::Scene });

    registration.popup("hierarchy.blank", "entity.create");
    registration.popup("hierarchy.entity", "entity.delete");
    registration.popup("hierarchy.entity", "entity.duplicate");
    registration.bind(ImGuiMod_Ctrl | ImGuiKey_D, "entity.duplicate");
}

} // namespace editor
