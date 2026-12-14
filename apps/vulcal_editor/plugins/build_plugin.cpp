#include "vulcal_editor/plugins/builtin_plugins.h"

#include "base/path_utils.h"
#include "common/application_paths.h"
#include "common/process.h"
#include "common/project_paths.h"
#include "vulcal_editor/core/editor_registry.h"

#include <IconsLucide.h>

namespace editor {
namespace {

std::filesystem::path absolute_path(const std::filesystem::path& path) {
    std::error_code error;
    const auto absolute = std::filesystem::absolute(path, error);
    if (error) throw std::runtime_error("Could not resolve absolute path: " + path.string());
    return absolute.lexically_normal();
}

void build_project(const EditorSession& session, const BuildPlugin::Tools& tools) {
    session.require_edit_mode();
    if (!session.has_project()) throw std::logic_error("Open a project before building");
    const auto& build_info = session.project_info().build_info;
    if (!build_info || build_info->open_scene.empty()) throw std::logic_error("Configure Build Settings before building");
    if (!tools.find_executable || !tools.run_process) throw std::logic_error("Build process services are unavailable");

    const auto build_tool = tools.find_executable("vulcal_build");
    if (build_tool.empty()) throw std::runtime_error("Could not find vulcal_build beside the editor or on PATH");
    const auto player = tools.find_executable("vulcal_player");
    if (player.empty()) throw std::runtime_error("Could not find vulcal_player beside the editor or on PATH");

    const std::vector<std::string> arguments{
        base::path_to_utf8(absolute_path(session.project_file())),
        base::path_to_utf8(absolute_path(player)),
    };
    const auto exit_code = tools.run_process(absolute_path(build_tool), arguments);
    if (exit_code != 0) throw std::runtime_error("Build failed with exit code " + std::to_string(exit_code));
}

void set_build_settings(EditorSession& session, const std::filesystem::path& scene_file, const std::filesystem::path& build_dir) {
    session.require_edit_mode();
    if (!session.has_project()) throw std::logic_error("Open a project before configuring build settings");
    std::error_code error;
    const auto scene = std::filesystem::canonical(scene_file, error);
    if (error || !std::filesystem::is_regular_file(scene)) {
        throw std::invalid_argument("Select an existing .vscene inside the project assets directory");
    }

    std::filesystem::path resolved_build_dir;
    if (!build_dir.empty()) {
        resolved_build_dir = absolute_path(build_dir);
    }
    const auto relative_scene  = base::relative_to(scene, session.project_directory());
    const auto relative_assets = base::relative_to(session.assets_directory(), session.project_directory());
    if (relative_scene.empty() || relative_assets.empty()) {
        throw std::invalid_argument("Build scene must be inside the project directory");
    }
    apps::project_paths::validate_scene_path(relative_scene, relative_assets, "Build scene");
    session.set_build_info(BuildInfo{ .open_scene = relative_scene, .build_dir = resolved_build_dir });
}

void draw_settings(UILayout& ui, const EditorContext& ctx, BuildSettingsParams& p) {
    const auto& files = ctx.interaction().files;
    ui.label(ICON_LC_MONITOR_PLAY "  Startup scene");
    ui.value_with_tools(p.scene_file_.empty() ? "Choose a scene" : base::path_to_utf8(p.scene_file_), 1, [&](UILayout& tools) {
        if (!tools.button(ICON_LC_FOLDER_OPEN "###browse_scene", "Browse scene")) return;
        if (auto path = files.open_file({ "Vulcal Scene", "vscene" }, ctx.session().assets_directory())) p.scene_file_ = *path;
    });
    ui.label(ICON_LC_FOLDER_OUTPUT "  Output directory");
    auto& output = p.output_directory_;
    ui.value_with_tools(output.empty() ? "Default: project/build" : base::path_to_utf8(output), 2, [&](UILayout& tools) {
        if (tools.button(ICON_LC_FOLDER_OPEN "###browse_output", "Browse output directory")) {
            if (auto path = files.pick_folder(output.empty() ? ctx.session().build_directory() : output)) output = *path;
        }
        tools.enabled(!output.empty(), [&](UILayout& reset) {
            if (reset.button(ICON_LC_ROTATE_CCW "###reset_output", "Use default output directory")) output.clear();
        });
    });
}

} // namespace

BuildPlugin::Tools BuildPlugin::native_tools() {
    return { [](std::string_view name) { return apps::app_paths::find_executable(name); }, apps::process::run_and_wait };
}

void BuildPlugin::register_editor(PluginRegistration& r) {
    const auto available = [](const EditorContext& ctx) { return !ctx.session().playing() && ctx.session().has_project(); };
    r.add_operator<BuildSettingsParams>({ .id_ = "project.build_settings", .label_ = "Build Settings...", .poll_ = available,
        .execute_ = [](const EditorContext& ctx, const BuildSettingsParams& p) {
            set_build_settings(ctx.session(), p.scene_file_, p.output_directory_);
            return OperatorResult::Finished;
        }, .invoke_ = Invoke::PropertiesDialog,
        .prepare_ = [](const EditorContext& ctx, BuildSettingsParams& p) {
            if (const auto& info = ctx.session().project_info().build_info) {
                p.scene_file_ = ctx.session().project_directory() / info->open_scene;
                p.output_directory_ = info->build_dir;
            }
            return true;
        }, .draw_ = draw_settings,
        .ready_ = [](const EditorContext&, const BuildSettingsParams& p) { return !p.scene_file_.empty(); },
        .dialog_title_ = "Build Settings", .confirm_label_ = ICON_LC_SAVE "  Save###save" });
    r.add_operator({ "project.build", "Build", available, [this](const EditorContext& ctx) {
        build_project(ctx.session(), tools_);
        return OperatorResult::Finished;
    } });
    r.menu("File", "project.build_settings", true);
    r.menu("File", "project.build");
}

} // namespace editor
