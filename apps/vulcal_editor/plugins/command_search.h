#pragma once

#include "vulcal_editor/ui/operator_ui.h"

#include <vector>

namespace editor {
class PluginRegistration;

struct CommandSearchPlugin {
    static constexpr auto id = "vulcal.command_search";
    static constexpr auto command = "editor.command_search";
    void register_editor(PluginRegistration& registration);
};

namespace command_search {

// One draw pass only. The operation and its metadata belong to the registry.
struct Match {
    const OperatorInfo* op_;
    OperatorState state_;
    std::string category_;
    int score_;
};

std::vector<Match> search(const EditorContext& context, std::string_view query);

} // namespace command_search
} // namespace editor
