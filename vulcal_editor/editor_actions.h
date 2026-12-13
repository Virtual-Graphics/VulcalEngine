#pragma once

#include <exception>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "scene/entity.h"

namespace apps::nfd {
struct FileFilter;
}
namespace vulcal::asset {
class AssetManager;
class GPUResourceRegistry;
} // namespace vulcal::asset

namespace editor {

class EditorSession;

// User operation workflows shared by menus and shortcuts. Dependencies outlive
// the actions; errors propagate to the UI for presentation.
class EditorActions {
public:
    struct Dialogs {
        std::function<std::optional<std::filesystem::path>(const apps::nfd::FileFilter&, const std::filesystem::path&)> open_file;
        std::function<std::optional<std::filesystem::path>(const apps::nfd::FileFilter&, const std::filesystem::path&,
                                                           const std::filesystem::path&)>
                save_file;
    };

    EditorActions(EditorSession& context, vulcal::asset::AssetManager& assets, vulcal::asset::GPUResourceRegistry& gpu_resources);
    EditorActions(EditorSession& context, vulcal::asset::AssetManager& assets, vulcal::asset::GPUResourceRegistry& gpu_resources,
                  Dialogs dialogs);

    void new_scene();
    bool open_scene();
    bool save_scene();
    bool save_scene_as();
    bool import_mesh_asset();
    bool import_material_asset();
    bool import_texture_asset();
    bool import_skybox_texture_asset();
    bool assign_script();

    template<typename Operation>
    void run_guarded(Operation&& operation) noexcept {
        try {
            operation();
        } catch (const std::exception& error) {
            error_ = error.what();
        } catch (...) {
            error_ = "Unknown editor operation error";
        }
    }

    std::optional<std::string> take_error() {
        auto error = error_;
        error_.reset();
        return error;
    }

private:
    vulcal::scene::Entity require_selected_mesh_renderer(const char* asset_name) const;
    vulcal::scene::Entity require_selected_sprite_renderer(const char* asset_name) const;
    vulcal::scene::Entity require_selected_script() const;
    EditorSession& context_;
    vulcal::asset::AssetManager& assets_;
    vulcal::asset::GPUResourceRegistry& gpu_resources_;
    Dialogs dialogs_;
    std::optional<std::string> error_;
};

} // namespace editor
