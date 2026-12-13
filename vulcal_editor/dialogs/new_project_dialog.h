#pragma once

#include "vulcal_editor/dialogs/dialog.h"

#include <filesystem>

namespace editor {

class EditorActions;
class EditorSession;

class NewProjectDialog final : public Dialog {
public:
    NewProjectDialog(const EditorSession& context, EditorActions& actions);
    void open();

private:
    void draw_contents() override;

    const EditorSession& context_;
    EditorActions& actions_;
    std::string name_;
    std::filesystem::path directory_;
    std::string error_;
};

} // namespace editor
