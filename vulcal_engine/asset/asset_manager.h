#pragma once

#include "asset/asset_cache.h"
#include "asset/asset_id.h"
#include "asset/asset_library.h"
#include "asset/res/font_asset.h"
#include "asset/res/material_asset.h"
#include "render/resources/mesh_data.h"
#include "render/resources/texture_data.h"

#include <filesystem>
#include <memory>
#include <string>

namespace vulcal::resource {
class ResourceProvider;
}

namespace vulcal::asset {

// Caches immutable CPU data; does not require a Renderer or graphics context.
class AssetManager {
public:
    explicit AssetManager(std::filesystem::path assets_lib_dir = {});
    explicit AssetManager(std::shared_ptr<const resource::ResourceProvider> provider, std::string logical_dir_for_lib = {});
    AssetManager(const AssetManager&)            = delete;
    AssetManager& operator=(const AssetManager&) = delete;

    // Nil selects the shared default. Other IDs resolve from memory or the runtime library.
    std::shared_ptr<const vulchovy::render::MeshData> load_mesh(MeshAssetID id);
    std::shared_ptr<const MaterialData> load_material(MaterialAssetID id);
    std::shared_ptr<const vulchovy::render::TextureData> load_texture(TextureAssetID id);
    std::shared_ptr<const PrefabData> load_prefab(PrefabAssetID id);
    std::shared_ptr<const AudioData> load_audio(AudioAssetID id);
    std::shared_ptr<const FontData> load_font(FontAssetID id);

    // Procedural IDs are valid until invalidation, clear, or directory change.
    MeshAssetID add_mesh(vulchovy::render::MeshData mesh);
    MaterialAssetID add_material(MaterialData material);
    TextureAssetID add_texture(vulchovy::render::TextureData texture);
    PrefabAssetID add_prefab(PrefabData prefab);
    AudioAssetID add_audio(AudioData audio);
    FontAssetID add_font(FontData font);

    void invalidate(MeshAssetID id);
    void invalidate(MaterialAssetID id);
    void invalidate(TextureAssetID id);
    void invalidate(PrefabAssetID id);
    void invalidate(AudioAssetID id);
    void invalidate(FontAssetID id);
    void clear();
    void set_library(std::filesystem::path assets_lib_dir);
    void set_provider(std::shared_ptr<const resource::ResourceProvider> provider, std::string logical_dir_for_lib = {});

private:
    AssetLibrary library_;
    AssetCache<vulchovy::render::MeshData, MeshAssetID> meshes_;
    AssetCache<MaterialData, MaterialAssetID> materials_;
    AssetCache<vulchovy::render::TextureData, TextureAssetID> textures_;
    AssetCache<PrefabData, PrefabAssetID> prefabs_;
    AssetCache<AudioData, AudioAssetID> audios_;
    AssetCache<FontData, FontAssetID> fonts_;
    std::shared_ptr<const MaterialData> default_material_;
};

} // namespace vulcal::asset
