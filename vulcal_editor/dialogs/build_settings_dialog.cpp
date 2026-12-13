#include "vulcal_editor/dialogs/build_settings_dialog.h"

#include "base/path_utils.h"
#include "common/nfd/file_dialog.h"
#include "vulcal_editor/editor_actions.h"
#include "vulcal_editor/core/editor_session.h"
#include "vulcal_editor/ui/ui_layout.h"

#include <IconsLucide.h>
#include <algorithm>
#include <imgui.h>

namespace editor {

BuildSettingsDialog::BuildSettingsDialog(const EditorSession& context, EditorActions& actions)
        : Dialog("Build Settings"), context_(context), actions_(actions) {}

void BuildSettingsDialog::open() {
    const auto& build_info = context_.project_info().build_info;
    scene_file_ = build_info ? context_.project_directory() / build_info->open_scene : std::filesystem::path{};
    output_directory_ = build_info ? build_info->build_dir : std::filesystem::path{};
    error_.clear();
    request_open();
}

void BuildSettingsDialog::draw_contents() {
    UILayout ui;
    const float width = std::min(30 * ImGui::GetFontSize(), ImGui::GetMainViewport()->WorkSize.x * 0.9f);
    ui.label(ICON_LC_MONITOR_PLAY "  Startup scene");
    ui.value_with_tools(scene_file_.empty() ? "Choose a scene" : base::path_to_utf8(scene_file_), 1, [&](UILayout& tools) {
        if (!tools.button(ICON_LC_FOLDER_OPEN "###browse_scene", "Browse scene")) return;
        try {
            if (auto path = apps::nfd::open_file(apps::nfd::FileFilter{ "Vulcal Scene", "vscene" }, context_.assets_directory())) {
                scene_file_ = *path;
                error_.clear();
            }
        } catch (const std::exception& error) {
            error_ = error.what();
        }
    }, width);

    ui.label(ICON_LC_FOLDER_OUTPUT "  Output directory");
    const auto output = output_directory_.empty() ? "Default: project/build" : base::path_to_utf8(output_directory_);
    ui.value_with_tools(output, 2, [&](UILayout& tools) {
        if (tools.button(ICON_LC_FOLDER_OPEN "###browse_output", "Browse output directory")) {
            try {
                if (auto path = apps::nfd::pick_folder(output_directory_.empty() ? context_.build_directory() : output_directory_)) {
                    output_directory_ = *path;
                    error_.clear();
                }
            } catch (const std::exception& error) {
                error_ = error.what();
            }
        }
        tools.enabled(!output_directory_.empty(), [&](UILayout& reset) {
            if (reset.button(ICON_LC_ROTATE_CCW "###reset_output", "Use default output directory")) output_directory_.clear();
        });
    }, width);

    draw_inline_error(error_);
    ui.separator();
    ui.enabled(!context_.playing() && !scene_file_.empty(), [&](UILayout& footer) {
        if (!footer.primary_button(ICON_LC_SAVE "  Save###save")) return;
        try {
            actions_.set_build_settings(scene_file_, output_directory_);
            close();
        } catch (const std::exception& error) {
            error_ = error.what();
        }
    });
    ui.same_line();
    if (ui.button("Cancel")) close();
}

} // namespace editor
