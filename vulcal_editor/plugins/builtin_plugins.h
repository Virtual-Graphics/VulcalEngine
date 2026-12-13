#pragma once

#include <functional>

namespace editor {

class BuildSettingsDialog;
class EditorActions;
class NewProjectDialog;
class PluginRegistration;
class ViewportPanel;
class Workspace;

struct ProjectPlugin {
    static constexpr auto id = "vulcal.project";
    EditorActions& actions_;
    NewProjectDialog& new_project_;
    BuildSettingsDialog& settings_;
    ViewportPanel& viewport_;
    void register_editor(PluginRegistration& registration);
};

struct ComponentDrawers {
    static constexpr auto id = "vulcal.component_drawers";
    void register_editor(PluginRegistration& registration);
};

struct AssetPlugin {
    static constexpr auto id = "vulcal.asset";
    EditorActions& actions_;
    void register_editor(PluginRegistration& registration);
};

struct HistoryPlugin {
    static constexpr auto id = "vulcal.history";
    void register_editor(PluginRegistration& registration);
};

struct ScenePlugin {
    static constexpr auto id = "vulcal.scene";
    EditorActions& actions_;
    std::function<void()> play_;
    void register_editor(PluginRegistration& registration);
};

struct ViewPlugin {
    static constexpr auto id = "vulcal.view";
    Workspace& workspace_;
    bool& show_debug_lines_;
    ViewportPanel& viewport_;
    void register_editor(PluginRegistration& registration);
};

} // namespace editor
