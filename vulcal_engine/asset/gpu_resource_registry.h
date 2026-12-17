#pragma once

#include "asset/asset_id.h"
#include "asset/res/font_asset.h"
#include "asset/res/material_asset.h"
#include "render/resources/material.h"
#include "render/resources/mesh_data.h"
#include "render/resources/resources_handle.h"
#include "render/resources/texture_data.h"

#include <array>
#include <memory>
#include <unordered_map>

namespace vulchovy::render {
class Renderer;
}

namespace vulcal::asset {

class AssetManager;

// Assets 与 Renderer 的适配层，拥有 AssetID 到 Renderer Resource Handle 的映射
// Renderer 缓存了创建过的 GPU 资源，通过 Resource Handle 索引，而在 Scene 中我们使用 AssetID 索引 Assets
// 所以我们需要一张 AssetID -> GPU Handle 的登记表。
class GPUResourceRegistry {
public:
    GPUResourceRegistry(AssetManager& assets, vulchovy::render::Renderer& renderer);
    ~GPUResourceRegistry();
    GPUResourceRegistry(const GPUResourceRegistry&)            = delete;
    GPUResourceRegistry& operator=(const GPUResourceRegistry&) = delete;

    // Returned handles are borrowed; callers must not destroy them directly.
    vulchovy::render::MeshHandle resolve(MeshAssetID id);
    vulchovy::render::MaterialHandle resolve(MaterialAssetID id);
    vulchovy::render::TextureHandle resolve(TextureAssetID id);
    vulchovy::render::TextureHandle resolve(FontAssetID id);

    // Returns cached CPU MeshData / FontData if already resolved, or nullptr.
    const vulchovy::render::MeshData* find_mesh_data(MeshAssetID id) const;
    const FontData* find_font_data(FontAssetID id) const;

    // Releases GPU handles; CPU data remains in AssetManager.
    void invalidate(MeshAssetID id);
    void invalidate(MaterialAssetID id);
    void invalidate(TextureAssetID id);
    void invalidate(FontAssetID id);
    void clear();

private:
    struct MeshEntry {
        std::shared_ptr<const vulchovy::render::MeshData> source_;
        vulchovy::render::MeshHandle handle_;
    };
    struct MaterialEntry {
        std::shared_ptr<const MaterialData> source_;
        std::array<vulchovy::render::TextureHandle, 5> textures_{};
        vulchovy::render::MaterialHandle handle_;
    };
    struct TextureEntry {
        std::shared_ptr<const vulchovy::render::TextureData> source_;
        vulchovy::render::TextureHandle handle_;
    };
    struct FontEntry {
        std::shared_ptr<const FontData> source_;
        vulchovy::render::TextureHandle handle_;
    };

    AssetManager& assets_;
    vulchovy::render::Renderer& renderer_;
    std::unordered_map<MeshAssetID, MeshEntry> meshes_;
    std::unordered_map<MaterialAssetID, MaterialEntry> materials_;
    std::unordered_map<TextureAssetID, TextureEntry> textures_;
    std::unordered_map<FontAssetID, FontEntry> fonts_;
};

} // namespace vulcal::asset
