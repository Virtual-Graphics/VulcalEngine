#pragma once

#include "vulcal_editor/workspace/workspace.h"

#include <string>

namespace editor {

class PluginRegistration;

struct WorkspaceParams {
    std::string id_;
    std::string name_;
};

struct WorkspacePlugin {
    static constexpr auto id = "vulcal.workspace";
    void register_editor(PluginRegistration& registration);
    WorkspacePreferences preferences_;
};

} // namespace editor
