#include "vulcal_editor/plugins/entity_plugin.h"

#include "vulcal_editor/core/editor_context.h"
#include "vulcal_editor/core/editor_registry.h"

#include <IconsLucide.h>

namespace editor {

void EntityPlugin::register_editor(PluginRegistration& registration) {
    const auto editable = [](const EditorContext& ctx) { return ctx.session().has_scene() && !ctx.session().playing(); };
    const auto has_target = [editable](const EditorContext& ctx) { return editable(ctx) && ctx.target_entity(); };
    const auto can_duplicate = [has_target](const EditorContext& ctx) {
        return has_target(ctx) && !ctx.target_entity().has_component<vulcal::scene::EnvironmentComponent>();
    };

    registration.add_operator({ "entity.create", "Create Entity", editable, [](const EditorContext& ctx) {
        ctx.document().create_entity();
        return OperatorResult::Finished;
    }, {}, {}, ICON_LC_PLUS });
    registration.toolbar("entity.create", ToolbarGroup::Left, ToolbarStyle::Label);
    registration.add_operator({ "entity.delete", "Delete Entity", has_target, [](const EditorContext& ctx) {
        ctx.document().destroy_entity(ctx.target_entity());
        return OperatorResult::Finished;
    } });
    registration.add_operator({ "entity.duplicate", "Duplicate Entity", can_duplicate, [](const EditorContext& ctx) {
        ctx.document().duplicate_entity(ctx.target_entity());
        return OperatorResult::Finished;
    } });

    registration.popup("hierarchy.blank", "entity.create");
    registration.popup("hierarchy.entity", "entity.delete");
    registration.popup("hierarchy.entity", "entity.duplicate");
    registration.bind(ImGuiMod_Ctrl | ImGuiKey_D, "entity.duplicate");
}

} // namespace editor
