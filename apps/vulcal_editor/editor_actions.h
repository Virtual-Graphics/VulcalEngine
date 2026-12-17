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
#include "vulcal_editor/project/project_session.h"

namespace apps::nfd {
struct FileFilter;
}
namespace vulcal::asset {
class AssetManager;
class GPUResourceRegistry;
}
namespace vulcal::audio {
class AudioEngine;
} // namespace vulcal::asset

namespace editor {

class EditorContext;

// User operation workflows shared by menus and shortcuts. Dependencies outlive
// the actions; errors propagate to the UI for presentation.
class EditorActions {
public:
    struct Dialogs {
        std::function<std::optional<std::filesystem::path>(const apps::nfd::FileFilter&, const std::filesystem::path&)> open_file;
        std::function<std::optional<std::filesystem::path>(const apps::nfd::FileFilter&, const std::filesystem::path&,
                                                           const std::filesystem::path&)>
                save_file;
        std::function<std::filesystem::path(std::string_view)> find_executable;
        std::function<int(const std::filesystem::path&, const std::vector<std::string>&)> run_process;
    };

    EditorActions(EditorContext& context, vulcal::asset::AssetManager& assets, vulcal::asset::GPUResourceRegistry& gpu_resources);
    EditorActions(EditorContext& context, vulcal::asset::AssetManager& assets, vulcal::asset::GPUResourceRegistry& gpu_resources,
                  Dialogs dialogs);

    void create_project(const std::filesystem::path& directory, const std::string& name);
    void open_project();
    void open_project(const std::filesystem::path& project_file);
    void build_project();
    void set_build_settings(const std::filesystem::path& scene_file, const std::filesystem::path& build_dir);
    void new_scene();
    void open_scene();
    void open_scene(const std::filesystem::path& scene_file);
    void save_scene();
    void save_scene_as();
    void import_mesh_asset();
    void import_mesh_asset(const std::filesystem::path& path);
    void import_model_asset();
    void import_model_asset(const std::filesystem::path& path);
    void import_material_asset();
    void import_material_asset(const std::filesystem::path& path);
    void import_texture_asset();
    void import_texture_asset(const std::filesystem::path& path);
    void import_skybox_texture_asset();
    void import_skybox_texture_asset(const std::filesystem::path& path);
    void import_audio_asset();
    void import_audio_asset(const std::filesystem::path& path);
    void preview_audio_asset();
    void stop_audio_preview();
    void set_audio_engine(vulcal::audio::AudioEngine* audio) { audio_ = audio; }
    void assign_script();
    void assign_script(const std::filesystem::path& path);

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
    vulcal::scene::Entity require_selected_audio_source(const char* asset_name) const;
    vulcal::scene::Entity require_selected_script() const;
    EditorContext& context_;
    ProjectSession projects_;
    vulcal::asset::AssetManager& assets_;
    vulcal::asset::GPUResourceRegistry& gpu_resources_;
    vulcal::audio::AudioEngine* audio_ = nullptr;
    std::uint64_t preview_voice_       = 0;
    Dialogs dialogs_;
    std::optional<std::string> error_;
};

} // namespace editor
