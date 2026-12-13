#pragma once

#include "vulcal_editor/dialogs/dialog.h"

#include <filesystem>

namespace editor {

class EditorActions;
class EditorSession;

class BuildSettingsDialog final : public Dialog {
public:
    BuildSettingsDialog(const EditorSession& context, EditorActions& actions);
    void open();

private:
    void draw_contents() override;

    const EditorSession& context_;
    EditorActions& actions_;
    std::filesystem::path scene_file_;
    std::filesystem::path output_directory_;
    std::string error_;
};

} // namespace editor
