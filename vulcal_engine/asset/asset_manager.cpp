#include "asset/asset_manager.h"

#include "asset/builtin_meshes.h"
#include "base/profiler.h"

#include "base/logger.h"
#include "base/path_utils.h"

#include <exception>
#include <string_view>
#include <utility>

namespace vulcal::asset {
namespace {

template<typename T, typename ID, typename Loader>
std::shared_ptr<const T> load_cooked_asset(AssetCache<T, ID>& cache,
                                           const std::filesystem::path& directory,
                                           ID id, std::string_view type,
                                           bool has_provider, Loader&& loader) {
    if (id.is_nil()) {
        return {};
    }
    if (auto data = cache.find(id)) {
        return data;
    }
    if (!has_provider || cache.failed(id)) {
        return {};
    }

    VULCAL_PROFILE_SCOPE_NAMED("Load asset from disk");
    VULCAL_PROFILE_TEXT(type.data(), type.size());
    try {
        auto data = std::make_shared<const T>(std::forward<Loader>(loader)());
        cache.store(id, data);
        base::log::debug("[asset][manager] loaded {} {} from {}", type, id.to_string(), directory.string());
        return data;
    } catch (const std::exception& error) {
        cache.mark_failed(id);
        base::log::error("[asset][manager] could not load {} {} from {}: {} (failure cached until invalidation)", type, id.to_string(),
                         directory.string(), error.what());
        return {};
    }
}

} // namespace

AssetManager::AssetManager(std::filesystem::path assets_lib_dir)
        : library_(std::move(assets_lib_dir)),
          default_material_(std::make_shared<const MaterialData>()) {
    if (library_.has_provider()) base::log::info("[asset][manager] assets cooked library directory is {}", library_.directory().string());
}

AssetManager::AssetManager(std::shared_ptr<const resource::ResourceProvider> provider, std::string logical_dir_for_lib)
        : library_(std::move(provider), std::move(logical_dir_for_lib)),
          default_material_(std::make_shared<const MaterialData>()) {}

std::shared_ptr<const vulchovy::render::MeshData> AssetManager::load_mesh(MeshAssetID id) {
    if (auto cached = meshes_.find(id)) {
        return cached;
    }
    if (const auto builtin = find_builtin_mesh_type(id)) {
        auto data = std::make_shared<const vulchovy::render::MeshData>(generate_builtin_mesh(*builtin));
        meshes_.store(id, data);
        base::log::debug("[asset][manager] generated built-in {} mesh {}", builtin_mesh_name(*builtin), id.to_string());
        return data;
    }
    return load_cooked_asset<vulchovy::render::MeshData>(meshes_, library_.directory(), id, "mesh", library_.has_provider(),
                                                [&] { return library_.load_mesh(id); });
}

std::shared_ptr<const MaterialData> AssetManager::load_material(MaterialAssetID id) {
    if (id.is_nil()) return default_material_;
    return load_cooked_asset<MaterialData>(materials_, library_.directory(), id, "material", library_.has_provider(),
                                           [&] { return library_.load_material(id); });
}

std::shared_ptr<const vulchovy::render::TextureData> AssetManager::load_texture(TextureAssetID id) {
    return load_cooked_asset<vulchovy::render::TextureData>(textures_, library_.directory(), id, "texture", library_.has_provider(),
                                                   [&] { return library_.load_texture(id); });
}

std::shared_ptr<const PrefabData> AssetManager::load_prefab(PrefabAssetID id) {
    return load_cooked_asset<PrefabData>(prefabs_, library_.directory(), id, "prefab", library_.has_provider(),
                                         [&] { return library_.load_prefab(id); });
}

std::shared_ptr<const AudioData> AssetManager::load_audio(AudioAssetID id) {
    return load_cooked_asset<AudioData>(audios_, library_.directory(), id, "audio", library_.has_provider(),
                                        [&] { return library_.load_audio(id); });
}

std::shared_ptr<const FontData> AssetManager::load_font(FontAssetID id) {
    return load_cooked_asset<FontData>(fonts_, library_.directory(), id, "font", library_.has_provider(),
                                       [&] { return library_.load_font(id); });
}

MeshAssetID AssetManager::add_mesh(vulchovy::render::MeshData mesh) {
    const auto id = MeshAssetID::generate();
    auto data = std::make_shared<const vulchovy::render::MeshData>(std::move(mesh));
    meshes_.store(id, data);
    base::log::debug("[asset][manager] registered procedural mesh {} ({} vertices, {} indices)", id.to_string(), data->vertices_.size(),
                     data->indices_.size());
    return id;
}

MaterialAssetID AssetManager::add_material(MaterialData material) {
    const auto id = MaterialAssetID::generate();
    materials_.store(id, std::make_shared<const MaterialData>(std::move(material)));
    base::log::debug("[asset][manager] registered material {}", id.to_string());
    return id;
}

TextureAssetID AssetManager::add_texture(vulchovy::render::TextureData texture) {
    const auto id = TextureAssetID::generate();
    auto data     = std::make_shared<const vulchovy::render::TextureData>(std::move(texture));
    textures_.store(id, data);
    base::log::debug("[asset][manager] registered procedural texture {} ({}x{})", id.to_string(), data->width_, data->height_);
    return id;
}

PrefabAssetID AssetManager::add_prefab(PrefabData prefab) {
    const auto id = PrefabAssetID::generate();
    prefabs_.store(id, std::make_shared<const PrefabData>(std::move(prefab)));
    base::log::debug("[asset][manager] registered procedural prefab {}", id.to_string());
    return id;
}

AudioAssetID AssetManager::add_audio(AudioData audio) {
    const auto id = AudioAssetID::generate();
    audios_.store(id, std::make_shared<const AudioData>(std::move(audio)));
    base::log::debug("[asset][manager] registered procedural audio {}", id.to_string());
    return id;
}

FontAssetID AssetManager::add_font(FontData font) {
    const auto id = FontAssetID::generate();
    fonts_.store(id, std::make_shared<const FontData>(std::move(font)));
    base::log::debug("[asset][manager] registered procedural font {}", id.to_string());
    return id;
}

void AssetManager::invalidate(MeshAssetID id) {
    if (meshes_.erase(id)) {
        base::log::debug("[asset][manager] invalidated mesh {}", id.to_string());
    }
}

void AssetManager::invalidate(MaterialAssetID id) {
    if (materials_.erase(id)) {
        base::log::debug("[asset][manager] invalidated material {}", id.to_string());
    }
}

void AssetManager::invalidate(TextureAssetID id) {
    if (textures_.erase(id)) {
        base::log::debug("[asset][manager] invalidated texture {}", id.to_string());
    }
}

void AssetManager::invalidate(PrefabAssetID id) {
    if (prefabs_.erase(id)) {
        base::log::debug("[asset][manager] invalidated prefab {}", id.to_string());
    }
}

void AssetManager::invalidate(AudioAssetID id) {
    if (audios_.erase(id)) {
        base::log::debug("[asset][manager] invalidated audio {}", id.to_string());
    }
}

void AssetManager::invalidate(FontAssetID id) {
    if (fonts_.erase(id)) {
        base::log::debug("[asset][manager] invalidated font {}", id.to_string());
    }
}

void AssetManager::clear() {
    if (!meshes_.empty() || !materials_.empty() || !textures_.empty() || !prefabs_.empty() || !audios_.empty() || !fonts_.empty()) {
        base::log::debug("[asset][manager] clearing CPU cache ({} meshes, {} materials, {} textures, {} prefabs, {} audios, {} fonts, {} cached failures)",
                         meshes_.size(), materials_.size(), textures_.size(), prefabs_.size(), audios_.size(), fonts_.size(),
                         meshes_.failure_count() + materials_.failure_count() + textures_.failure_count() + prefabs_.failure_count() + audios_.failure_count() + fonts_.failure_count());
    }
    meshes_.clear();
    materials_.clear();
    textures_.clear();
    prefabs_.clear();
    audios_.clear();
    fonts_.clear();
}

void AssetManager::set_library(std::filesystem::path assets_lib_dir) {
    AssetLibrary library{ std::move(assets_lib_dir) };
    const auto directory = library.directory().empty() ? "<memory only>" : base::path_to_utf8(library.directory());
    clear();
    library_ = std::move(library);

    base::log::info("[asset][manager] assets cooked library directory set to {}", directory);
}

void AssetManager::set_provider(std::shared_ptr<const resource::ResourceProvider> provider, std::string logical_dir_for_lib) {
    clear();
    library_ = AssetLibrary{ std::move(provider), std::move(logical_dir_for_lib) };

    base::log::info("[asset][manager] assets cooked library directory set to {}",
                    library_.directory().empty() ? "<resource provider>" : library_.directory().string());
}

} // namespace vulcal::asset
