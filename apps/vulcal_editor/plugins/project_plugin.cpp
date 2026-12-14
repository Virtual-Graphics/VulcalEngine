#include "vulcal_editor/plugins/builtin_plugins.h"

#include "base/path_utils.h"
#include "vulcal_editor/core/editor_registry.h"
#include "vulcal_editor/project/project_session.h"

#include <IconsLucide.h>

namespace editor {
namespace {

void draw_project(UILayout& ui, const EditorContext& ctx, NewProjectParams& params) {
    ui.label(ICON_LC_PACKAGE "  Project name");
    ui.input_text("##name", params.name_);
    ui.label(ICON_LC_FOLDER "  Project directory");
    auto& directory = params.directory_;
    ui.value_with_tools(directory.empty() ? "Choose an existing directory" : base::path_to_utf8(directory), 1, [&](UILayout& tools) {
        if (!tools.button(ICON_LC_FOLDER_OPEN "###browse_directory", "Browse project directory")) return;
        if (auto path = ctx.interaction().files.pick_folder(directory)) {
            directory = *path;
            if (params.name_.empty()) params.name_ = base::path_to_utf8(directory.filename());
        }
    });
}

} // namespace

void ProjectPlugin::register_editor(PluginRegistration& r) {
    const auto editing = [](const EditorContext& ctx) { return !ctx.session().playing(); };
    r.add_operator<NewProjectParams>({ .id_ = "project.new", .label_ = "New Project...", .poll_ = editing,
        .execute_ = [this](const EditorContext& ctx, const NewProjectParams& p) {
            ProjectSession(ctx.session(), assets_, &gpu_).create(p.directory_, p.name_);
            return OperatorResult::Finished;
        }, .icon_ = ICON_LC_FOLDER_PLUS, .invoke_ = Invoke::PropertiesDialog,
        .prepare_ = [](const EditorContext&, NewProjectParams& p) {
            p.directory_ = std::filesystem::current_path();
            return true;
        }, .draw_ = draw_project,
        .ready_ = [](const EditorContext&, const NewProjectParams& p) { return !p.name_.empty() && !p.directory_.empty(); },
        .dialog_title_ = "New Project", .confirm_label_ = ICON_LC_PLUS "  Create###create" });
    r.add_operator<FileParams>({ .id_ = "project.open", .label_ = "Open Project...", .poll_ = editing,
        .execute_ = [this](const EditorContext& ctx, const FileParams& p) {
            ProjectSession(ctx.session(), assets_, &gpu_).open(p.path_);
            return OperatorResult::Finished;
        }, .icon_ = ICON_LC_FOLDER_OPEN,
        .prepare_ = [](const EditorContext& ctx, FileParams& p) {
            return p.choose(ctx.interaction().files.open_file({ "Vulcal Project", "vproj" }, {}));
        }, .ready_ = FileParams::selected });
    r.toolbar("project.new");
    r.toolbar("project.open");
    r.menu("File", "project.new");
    r.menu("File", "project.open");
}

} // namespace editor
