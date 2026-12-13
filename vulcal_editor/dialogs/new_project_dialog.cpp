#include "vulcal_editor/dialogs/new_project_dialog.h"

#include "base/logger.h"
#include "base/path_utils.h"
#include "common/nfd/file_dialog.h"
#include "vulcal_editor/editor_actions.h"
#include "vulcal_editor/core/editor_session.h"
#include "vulcal_editor/ui/ui_layout.h"

#include <IconsLucide.h>

namespace editor {

NewProjectDialog::NewProjectDialog(const EditorSession& context, EditorActions& actions)
        : Dialog("New Project"), context_(context), actions_(actions) {}

void NewProjectDialog::open() {
    name_.clear();
    directory_ = std::filesystem::current_path();
    error_.clear();
    request_open();
}

void NewProjectDialog::draw_contents() {
    UILayout ui;
    ui.label(ICON_LC_PACKAGE "  Project name");
    if (ui.input_text("##name", name_, form_width())) error_.clear();
    ui.label(ICON_LC_FOLDER "  Project directory");
    const auto directory = directory_.empty() ? "Choose an existing directory" : base::path_to_utf8(directory_);
    ui.value_with_tools(directory, 1, [&](UILayout& tools) {
        if (!tools.button(ICON_LC_FOLDER_OPEN "###browse_directory", "Browse project directory")) return;
        try {
            if (auto path = apps::nfd::pick_folder(directory_)) {
                directory_ = *path;
                if (name_.empty()) name_ = base::path_to_utf8(directory_.filename());
                error_.clear();
            }
        } catch (const std::exception& error) {
            base::log::error("[editor] could not choose project directory: {}", error.what());
            error_ = error.what();
        }
    }, form_width());

    draw_inline_error(error_);
    ui.separator();
    const bool can_create = !context_.playing() && !name_.empty() && !directory_.empty();
    ui.enabled(can_create, [&](UILayout& footer) {
        if (!footer.primary_button(ICON_LC_PLUS "  Create###create")) return;
        try {
            actions_.create_project(directory_, name_);
            close();
        } catch (const std::exception& error) {
            base::log::error("[editor] could not create project '{}' in {}: {}", name_, directory_.string(), error.what());
            error_ = error.what();
        }
    });
    ui.same_line();
    if (ui.button("Cancel")) close();
}

} // namespace editor
