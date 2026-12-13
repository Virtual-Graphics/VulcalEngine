#include "vulcal_editor/plugins/builtin_plugins.h"
#include "vulcal_editor/core/editor_registry.h"

#include <IconsLucide.h>

namespace editor {
namespace {

const apps::nfd::FileFilter scene_filter{ "Vulcal Scene", "vscene" };

bool choose_save_path(const EditorContext& ctx, FileParams& p) {
    auto& doc = ctx.document();
    return p.choose(ctx.interaction().files.save_file(scene_filter, doc.scene_dialog_directory(), doc.suggested_scene_name()));
}

OperatorResult save(const EditorContext& ctx, const FileParams& p) {
    if (!p.path_.empty()) ctx.document().save_scene_as(p.path_);
    else if (ctx.document().save_scene() == SceneDocument::SaveResult::NeedsPath) return OperatorResult::Disabled;
    return OperatorResult::Finished;
}

} // namespace

void ScenePlugin::register_editor(PluginRegistration& r) {
    const auto project_open = [](const EditorContext& ctx) { return !ctx.session().playing() && ctx.session().has_project(); };
    const auto editable = [](const EditorContext& ctx) { return ctx.session().has_project() && ctx.session().can_edit_scene(); };
    r.add_operator({ "scene.new", "New Scene", project_open, [](const EditorContext& ctx) {
        ctx.document().new_scene();
        return OperatorResult::Finished;
    } });
    r.add_operator<FileParams>({ .id_ = "scene.open", .label_ = "Open Scene...", .poll_ = project_open,
        .execute_ = [](const EditorContext& ctx, const FileParams& p) {
            ctx.document().open_scene(p.path_);
            return OperatorResult::Finished;
        }, .prepare_ = [](const EditorContext& ctx, FileParams& p) {
            return p.choose(ctx.interaction().files.open_file(scene_filter, ctx.document().scene_dialog_directory()));
        }, .ready_ = FileParams::selected });
    r.add_operator<FileParams>({ .id_ = "scene.save", .label_ = "Save Scene", .poll_ = editable,
        .execute_ = save, .icon_ = ICON_LC_SAVE,
        .prepare_ = [](const EditorContext& ctx, FileParams& p) {
            return ctx.document().has_scene_file() || choose_save_path(ctx, p);
        } });
    r.add_operator<FileParams>({ .id_ = "scene.save_as", .label_ = "Save Scene As...", .poll_ = editable,
        .execute_ = save, .prepare_ = choose_save_path, .ready_ = FileParams::selected });
    r.add_operator({ "scene.play", "Play", [](const EditorContext& ctx) { return ctx.session().can_edit_scene(); },
                     [](const EditorContext& ctx) { ctx.session().begin_play(); return OperatorResult::Finished; }, {}, {}, ICON_LC_PLAY });
    r.add_operator({ "scene.stop", "Stop", [](const EditorContext& ctx) { return ctx.session().playing(); },
                     [](const EditorContext& ctx) { ctx.session().end_play(); return OperatorResult::Finished; }, {}, {}, ICON_LC_SQUARE });

    r.toolbar("scene.save");
    r.toolbar("scene.play", ToolbarGroup::Center, ToolbarStyle::Positive);
    r.toolbar("scene.stop", ToolbarGroup::Center, ToolbarStyle::Destructive);
    r.menu("File", "scene.new", true);
    r.menu("File", "scene.open");
    r.menu("File", "scene.save");
    r.menu("File", "scene.save_as");
    r.menu("Scene", "scene.play");
    r.menu("Scene", "scene.stop");
    r.bind(ImGuiMod_Ctrl | ImGuiKey_N, "scene.new");
    r.bind(ImGuiMod_Ctrl | ImGuiKey_O, "scene.open");
    r.bind(ImGuiMod_Ctrl | ImGuiKey_S, "scene.save");
    r.bind(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S, "scene.save_as");
}

} // namespace editor
