#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vulcal::asset {
class AssetManager;
class GPUResourceRegistry;
}

namespace editor {

class EditorActions;
class EditorContext;
class PluginRegistration;
class ViewportPanel;
class Workspace;

struct FileParams {
    std::filesystem::path path_;
    bool choose(std::optional<std::filesystem::path> path) {
        if (!path) return false;
        path_ = std::move(*path);
        return true;
    }
    static bool selected(const EditorContext&, const FileParams& params) { return !params.path_.empty(); }
};

struct NewProjectParams {
    std::filesystem::path directory_;
    std::string name_;
};

struct BuildSettingsParams {
    std::filesystem::path scene_file_;
    std::filesystem::path output_directory_;
};

struct ProjectPlugin {
    static constexpr auto id = "vulcal.project";
    vulcal::asset::AssetManager& assets_;
    vulcal::asset::GPUResourceRegistry& gpu_;
    void register_editor(PluginRegistration& registration);
};

struct BuildPlugin {
    static constexpr auto id = "vulcal.build";
    struct Tools {
        std::function<std::filesystem::path(std::string_view)> find_executable;
        std::function<int(const std::filesystem::path&, const std::vector<std::string>&)> run_process;
    };
    static Tools native_tools();
    Tools tools_ = native_tools();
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
