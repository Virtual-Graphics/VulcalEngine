#include "vulcal_editor/editor_actions.h"

#include "asset/asset_manager.h"
#include "asset/gpu_resource_registry.h"
#include "asset_import/importers/audio_asset_importer.h"
#include "asset_import/importers/fbx_asset_importer.h"
#include "asset_import/importers/gltf_asset_importer.h"
#include "audio/audio_engine.h"
#include "asset_import/importers/material_asset_importer.h"
#include "asset_import/importers/obj_asset_importer.h"
#include "asset_import/importers/texture_asset_importer.h"
#include "asset_import/meta_data.h"
#include "base/logger.h"
#include "base/path_utils.h"
#include "base/string_utils.h"
#include "common/application_paths.h"
#include "common/nfd/file_dialog.h"
#include "common/process.h"
#include "common/project_paths.h"
#include "vulcal_editor/editor_context.h"
#include "scene/components.h"

#include <stdexcept>
#include <string>
#include <utility>

namespace editor {
namespace {

const apps::nfd::FileFilter project_filter{ "Vulcal Project", "vproj" };
const apps::nfd::FileFilter scene_filter{ "Vulcal Scene", "vscene" };
const apps::nfd::FileFilter obj_filter{ "Wavefront OBJ", "obj" };
const apps::nfd::FileFilter model_filter{ "3D Model", "gltf,glb,fbx" };
const apps::nfd::FileFilter material_filter{ "Vulcal Material", "vmat" };
const apps::nfd::FileFilter texture_filter{ "Image", "png,jpg,jpeg,bmp,tga,dds" };
const apps::nfd::FileFilter skybox_filter{ "Skybox Image", "hdr,exr,png,jpg,jpeg,bmp,tga" };
const apps::nfd::FileFilter audio_filter{ "Audio", "wav,mp3,ogg,flac" };
const apps::nfd::FileFilter script_filter{ "Lua Script", "lua" };

std::filesystem::path absolute_path(const std::filesystem::path& path) {
    std::error_code error;
    const auto absolute = std::filesystem::absolute(path, error);
    if (error) throw std::runtime_error("Could not resolve absolute path: " + path.string());
    return absolute.lexically_normal();
}

} // namespace

EditorActions::EditorActions(EditorContext& context, vulcal::asset::AssetManager& assets, vulcal::asset::GPUResourceRegistry& gpu_resources)
        : EditorActions(context, assets, gpu_resources,
                        Dialogs{
                            .open_file = [](const auto& filter, const auto& directory) { return apps::nfd::open_file(filter, directory); },
                            .save_file = [](const auto& filter, const auto& directory,
                                            const auto& name) { return apps::nfd::save_file(filter, directory, name); },
                            .find_executable = [](std::string_view name) { return apps::app_paths::find_executable(name); },
                            .run_process = [](const auto& executable, const auto& arguments) {
                                return apps::process::run_and_wait(executable, arguments);
                            },
                        }) {}

EditorActions::EditorActions(EditorContext& context, vulcal::asset::AssetManager& assets, vulcal::asset::GPUResourceRegistry& gpu_resources,
                             Dialogs dialogs)
        : context_(context),
          projects_(context, assets, &gpu_resources),
          assets_(assets),
          gpu_resources_(gpu_resources),
          dialogs_(std::move(dialogs)) {}

void EditorActions::create_project(const std::filesystem::path& directory, const std::string& name) {
    projects_.create(directory, name);
}

void EditorActions::open_project() {
    context_.require_edit_mode();
    if (auto path = dialogs_.open_file(project_filter, {})) open_project(*path);
}

void EditorActions::open_project(const std::filesystem::path& project_file) {
    projects_.open(project_file);
}

void EditorActions::build_project() {
    context_.require_edit_mode();
    if (!context_.has_project()) throw std::logic_error("Open a project before building");
    const auto& build_info = context_.project_info().build_info;
    if (!build_info || build_info->open_scene.empty()) throw std::logic_error("Configure Build Settings before building");
    if (!dialogs_.find_executable || !dialogs_.run_process) throw std::logic_error("Build process services are unavailable");

    const auto build_tool = dialogs_.find_executable("vulcal_build");
    if (build_tool.empty()) throw std::runtime_error("Could not find vulcal_build beside the editor or on PATH");
    const auto player = dialogs_.find_executable("vulcal_player");
    if (player.empty()) throw std::runtime_error("Could not find vulcal_player beside the editor or on PATH");

    const std::vector<std::string> arguments{
        base::path_to_utf8(absolute_path(context_.project_file())),
        base::path_to_utf8(absolute_path(player)),
    };
    const auto exit_code = dialogs_.run_process(absolute_path(build_tool), arguments);
    if (exit_code != 0) throw std::runtime_error("Build failed with exit code " + std::to_string(exit_code));
}

void EditorActions::set_build_settings(const std::filesystem::path& scene_file, const std::filesystem::path& build_dir) {
    context_.require_edit_mode();
    if (!context_.has_project()) throw std::logic_error("Open a project before configuring build settings");
    std::error_code error;
    const auto scene = std::filesystem::canonical(scene_file, error);
    if (error || !std::filesystem::is_regular_file(scene)) {
        throw std::invalid_argument("Select an existing .vscene inside the project assets directory");
    }

    std::filesystem::path resolved_build_dir;
    if (!build_dir.empty()) {
        resolved_build_dir = absolute_path(build_dir);
    }
    const auto relative_scene  = base::relative_to(scene, context_.project_directory());
    const auto relative_assets = base::relative_to(context_.assets_directory(), context_.project_directory());
    if (relative_scene.empty() || relative_assets.empty()) {
        throw std::invalid_argument("Build scene must be inside the project directory");
    }
    apps::project_paths::validate_scene_path(relative_scene, relative_assets, "Build scene");
    context_.set_build_info(BuildInfo{ .open_scene = relative_scene, .build_dir = resolved_build_dir });
}

void EditorActions::new_scene() { context_.new_scene(); }

void EditorActions::open_scene() {
    context_.require_edit_mode();
    if (auto path = dialogs_.open_file(scene_filter, context_.scene_dialog_directory())) open_scene(*path);
}

void EditorActions::open_scene(const std::filesystem::path& scene_file) {
    context_.require_edit_mode();
    context_.open_scene(scene_file);
}

void EditorActions::save_scene() {
    if (context_.save_scene() == EditorContext::SaveResult::NeedsPath) save_scene_as();
}

void EditorActions::save_scene_as() {
    context_.require_edit_mode();
    if (auto path = dialogs_.save_file(scene_filter, context_.scene_dialog_directory(), context_.suggested_scene_name())) {
        context_.save_scene_as(*path);
    }
}

vulcal::scene::Entity EditorActions::require_selected_mesh_renderer(const char* asset_name) const {
    context_.require_edit_mode();
    if (!context_.has_project()) throw std::logic_error("Open a project before importing assets");
    const auto target = context_.selected_entity();
    if (!context_.has_scene() || !target || !target.has_component<vulcal::scene::MeshRendererComponent>()) {
        throw std::invalid_argument(std::string("Select an entity with a Mesh Renderer before importing a ") + asset_name);
    }
    return target;
}

vulcal::scene::Entity EditorActions::require_selected_sprite_renderer(const char* asset_name) const {
    context_.require_edit_mode();
    if (!context_.has_project()) throw std::logic_error("Open a project before importing assets");
    const auto target = context_.selected_entity();
    if (!context_.has_scene() || !target || !target.has_component<vulcal::scene::SpriteRendererComponent>()) {
        throw std::invalid_argument(std::string("Select an entity with a Sprite Renderer before importing a ") + asset_name);
    }
    return target;
}

vulcal::scene::Entity EditorActions::require_selected_script() const {
    context_.require_edit_mode();
    if (!context_.has_project()) throw std::logic_error("Open a project before assigning a script");
    const auto target = context_.selected_entity();
    if (!context_.has_scene() || !target || !target.has_component<vulcal::scene::ScriptComponent>()) {
        throw std::invalid_argument("Select an entity with a Script component before assigning a script");
    }
    return target;
}

void EditorActions::assign_script() {
    const auto target = require_selected_script();
    if (auto path = dialogs_.open_file(script_filter, context_.assets_directory())) {
        if (context_.selected_entity() != target) throw std::runtime_error("The selected entity changed during script assignment");
        assign_script(*path);
    }
}

void EditorActions::assign_script(const std::filesystem::path& path) {
    const auto target = require_selected_script();
    std::error_code error;
    const auto selected = std::filesystem::canonical(path, error);
    if (error || !base::has_extension(selected, ".lua") || !std::filesystem::is_regular_file(selected)) {
        throw std::invalid_argument("Select an existing .lua script inside the project directory");
    }
    const auto relative = base::relative_to(selected, context_.project_directory());
    if (relative.empty()) {
        throw std::invalid_argument("The selected script is outside the project directory");
    }
    context_.set_component(target, vulcal::scene::ScriptComponent{ .script_path_ = base::path_to_utf8(relative) });
}

void EditorActions::import_mesh_asset() {
    const auto target = require_selected_mesh_renderer("mesh");
    if (auto path = dialogs_.open_file(obj_filter, context_.assets_directory())) {
        if (context_.selected_entity() != target) throw std::runtime_error("The selected entity changed during mesh import");
        import_mesh_asset(*path);
    }
}

void EditorActions::import_mesh_asset(const std::filesystem::path& path) {
    const auto target = require_selected_mesh_renderer("mesh");
    const auto id = apps::asset_import::ObjAssetImporter::import(path, context_.project_directory(), context_.library_directory());
    auto mesh = target.get_component<vulcal::scene::MeshRendererComponent>();
    mesh.mesh_asset_id_ = id;
    context_.set_component(target, mesh);
    base::log::debug("[editor] assigned mesh asset {} to entity '{}' ({})", id.to_string(),
                     target.get_component<vulcal::scene::TagComponent>().name_,
                     target.get_component<vulcal::scene::IDComponent>().id_.to_string());
    gpu_resources_.invalidate(id);
    assets_.invalidate(id);
}

void EditorActions::import_model_asset() {
    context_.require_edit_mode();
    if (!context_.has_project()) throw std::logic_error("Open or create a project before importing assets");
    if (auto path = dialogs_.open_file(model_filter, context_.assets_directory())) {
        import_model_asset(*path);
    }
}

void EditorActions::import_model_asset(const std::filesystem::path& path) {
    context_.require_edit_mode();
    if (!context_.has_project()) throw std::logic_error("Open or create a project before importing assets");
    const auto ext = base::lowercase_extension(path);
    const auto id  = (ext == ".fbx")
                         ? apps::asset_import::FbxAssetImporter::import(path, context_.project_directory(), context_.library_directory())
                         : apps::asset_import::GltfAssetImporter::import(path, context_.project_directory(), context_.library_directory());
    assets_.invalidate(id);
    const auto meta = apps::asset_import::read_metadata(apps::asset_import::metadata_path(path));
    for (const auto& [key, sub]: meta.sub_assets) {
        switch (sub.type) {
            case vulcal::asset::AssetType::Mesh: {
                const vulcal::asset::MeshAssetID sub_id{ sub.id };
                gpu_resources_.invalidate(sub_id);
                assets_.invalidate(sub_id);
                break;
            }
            case vulcal::asset::AssetType::Material: {
                const vulcal::asset::MaterialAssetID sub_id{ sub.id };
                gpu_resources_.invalidate(sub_id);
                assets_.invalidate(sub_id);
                break;
            }
            case vulcal::asset::AssetType::Texture: {
                const vulcal::asset::TextureAssetID sub_id{ sub.id };
                gpu_resources_.invalidate(sub_id);
                assets_.invalidate(sub_id);
                break;
            }
            case vulcal::asset::AssetType::Prefab:
                assets_.invalidate(vulcal::asset::PrefabAssetID{ sub.id });
                break;
            case vulcal::asset::AssetType::Audio:
                assets_.invalidate(vulcal::asset::AudioAssetID{ sub.id });
                break;
            case vulcal::asset::AssetType::Font: {
                const vulcal::asset::FontAssetID sub_id{ sub.id };
                gpu_resources_.invalidate(sub_id);
                assets_.invalidate(sub_id);
                break;
            }
        }
    }
    const auto prefab = assets_.load_prefab(id);
    if (!prefab) throw std::runtime_error("Could not load imported glTF prefab: " + id.to_string());
    context_.instantiate_prefab(*prefab);
    base::log::info("[editor] imported and instantiated glTF prefab {} from {}", id.to_string(), path.string());
}

void EditorActions::import_material_asset() {
    const auto target = require_selected_mesh_renderer("material");
    if (auto path = dialogs_.open_file(material_filter, context_.assets_directory())) {
        if (context_.selected_entity() != target) throw std::runtime_error("The selected entity changed during material import");
        import_material_asset(*path);
    }
}

void EditorActions::import_material_asset(const std::filesystem::path& path) {
    const auto target = require_selected_mesh_renderer("material");
    const auto id =
            apps::asset_import::MaterialAssetImporter::import(path, context_.project_directory(), context_.library_directory());
    auto mesh = target.get_component<vulcal::scene::MeshRendererComponent>();
    mesh.material_asset_id_ = id;
    context_.set_component(target, mesh);
    base::log::debug("[editor] assigned material asset {} to entity '{}' ({})", id.to_string(),
                     target.get_component<vulcal::scene::TagComponent>().name_,
                     target.get_component<vulcal::scene::IDComponent>().id_.to_string());
    gpu_resources_.invalidate(id);
    assets_.invalidate(id);
}

void EditorActions::import_texture_asset() {
    const auto target = require_selected_sprite_renderer("texture");
    if (auto path = dialogs_.open_file(texture_filter, context_.assets_directory())) {
        if (context_.selected_entity() != target) throw std::runtime_error("The selected entity changed during texture import");
        import_texture_asset(*path);
    }
}

void EditorActions::import_texture_asset(const std::filesystem::path& path) {
    const auto target = require_selected_sprite_renderer("texture");
    const auto id = apps::asset_import::TextureAssetImporter::import(path, context_.project_directory(), context_.library_directory());
    auto sprite = target.get_component<vulcal::scene::SpriteRendererComponent>();
    sprite.texture_asset_id_ = id;
    context_.set_component(target, sprite);
    base::log::debug("[editor] assigned texture asset {} to entity '{}' ({})", id.to_string(),
                     target.get_component<vulcal::scene::TagComponent>().name_,
                     target.get_component<vulcal::scene::IDComponent>().id_.to_string());
    gpu_resources_.invalidate(id);
    assets_.invalidate(id);
}

void EditorActions::import_skybox_texture_asset() {
    context_.require_edit_mode();
    const auto target = context_.selected_entity();
    if (!target || !target.has_component<vulcal::scene::EnvironmentComponent>()) {
        throw std::logic_error("Select an entity with an Environment component before importing a skybox texture");
    }
    if (auto path = dialogs_.open_file(skybox_filter, context_.assets_directory())) {
        if (context_.selected_entity() != target) {
            throw std::runtime_error("The selected entity changed during skybox texture import");
        }
        import_skybox_texture_asset(*path);
    }
}

void EditorActions::import_skybox_texture_asset(const std::filesystem::path& path) {
    context_.require_edit_mode();
    const auto target = context_.selected_entity();
    if (!target || !target.has_component<vulcal::scene::EnvironmentComponent>()) {
        throw std::logic_error("Select an entity with an Environment component before importing a skybox texture");
    }
    const auto id = apps::asset_import::TextureAssetImporter::import(path, context_.project_directory(), context_.library_directory());
    auto environment = target.get_component<vulcal::scene::EnvironmentComponent>();
    environment.skybox_texture_ = id;
    context_.set_component(target, environment);
    base::log::debug("[editor] assigned skybox texture asset {} to entity '{}' ({})", id.to_string(),
                     target.get_component<vulcal::scene::TagComponent>().name_,
                     target.get_component<vulcal::scene::IDComponent>().id_.to_string());
    gpu_resources_.invalidate(id);
    assets_.invalidate(id);
}

vulcal::scene::Entity EditorActions::require_selected_audio_source(const char* asset_name) const {
    const auto entity = context_.selected_entity();
    if (!entity || !entity.has_component<vulcal::scene::AudioSourceComponent>()) {
        throw std::logic_error(std::string("Select an entity with an Audio Source before importing an ") + asset_name);
    }
    return entity;
}

void EditorActions::import_audio_asset() {
    context_.require_edit_mode();
    if (!context_.has_project()) throw std::logic_error("Open or create a project before importing assets");
    const auto target = require_selected_audio_source("audio asset");
    if (auto path = dialogs_.open_file(audio_filter, context_.assets_directory())) {
        if (context_.selected_entity() != target) {
            throw std::runtime_error("The selected entity changed during audio import");
        }
        import_audio_asset(*path);
    }
}

void EditorActions::import_audio_asset(const std::filesystem::path& path) {
    context_.require_edit_mode();
    if (!context_.has_project()) throw std::logic_error("Open or create a project before importing assets");
    const auto target = require_selected_audio_source("audio asset");
    const auto id = apps::asset_import::AudioAssetImporter::import(path, context_.project_directory(), context_.library_directory());
    assets_.invalidate(id);
    auto audio = target.get_component<vulcal::scene::AudioSourceComponent>();
    audio.audio_asset_id_ = id;
    context_.set_component(target, audio);
    base::log::info("[editor] Assigned audio {} to entity {}", id.to_string(),
                    target.get_component<vulcal::scene::IDComponent>().id_.to_string());
}

void EditorActions::preview_audio_asset() {
    if (!audio_) return;
    stop_audio_preview();
    const auto target = require_selected_audio_source("audio asset");
    const auto& src   = target.get_component<vulcal::scene::AudioSourceComponent>();
    if (src.audio_asset_id_.is_nil()) return;
    auto data = assets_.load_audio(src.audio_asset_id_);
    if (!data) return;
    preview_voice_ = audio_->play(std::move(data), vulcal::audio::AudioPlayParams{
        .bus_      = src.bus_,
        .volume_   = src.volume_,
        .pitch_    = src.pitch_,
        .loop_     = false,
        .spatial_  = false,
        .one_shot_ = true,
    });
}

void EditorActions::stop_audio_preview() {
    if (audio_ && preview_voice_ != vulcal::audio::kInvalidVoiceID) {
        audio_->stop(preview_voice_);
        preview_voice_ = vulcal::audio::kInvalidVoiceID;
    }
}

} // namespace editor
