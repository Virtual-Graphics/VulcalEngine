#include "asset/gpu_resource_registry.h"

#include "base/profiler.h"

#include "asset/asset_manager.h"
#include "base/logger.h"
#include "render/renderer.h"

#include <utility>

namespace vulcal::asset {

namespace {

template<typename ID, typename Map, typename Load, typename Create, typename MakeEntry, typename Destroy>
auto resolve_entry(Map& entries, ID id, const char* kind, const char* profile_scope,
                   Load&& load, Create&& create, MakeEntry&& make_entry, Destroy&& destroy) {
    auto source = load();
    auto it     = entries.find(id);
    if (it != entries.end()) {
        if (source == it->second.source_) {
            return it->second.handle_;
        }

        base::log::debug("[asset][gpu] releasing stale {} {} (handle {})", kind, id.to_string(),
                         it->second.handle_.value_);
        destroy(it->second.handle_);
        entries.erase(it);
    }
    if (!source) {
        return decltype(create(*source)){};
    }

    VULCAL_PROFILE_SCOPE_DYNAMIC(profile_scope);
    const auto handle = create(*source);
    try {
        entries.emplace(id, make_entry(std::move(source), handle));
    } catch (...) {
        destroy(handle);
        throw;
    }
    base::log::debug("[asset][gpu] cached {} {} as handle {}", kind, id.to_string(), handle.value_);
    return handle;
}

template<typename ID, typename Map, typename Destroy>
void invalidate_entry(Map& entries, ID id, const char* kind, Destroy&& destroy) {
    if (const auto it = entries.find(id); it != entries.end()) {
        base::log::debug("[asset][gpu] invalidating {} {} (handle {})", kind, id.to_string(),
                         it->second.handle_.value_);
        destroy(it->second.handle_);
        entries.erase(it);
    }
}

template<typename Map, typename Destroy>
void release_all(Map& entries, Destroy&& destroy) {
    for (const auto& entry: entries) {
        destroy(entry.second.handle_);
    }
    entries.clear();
}

} // namespace

GPUResourceRegistry::GPUResourceRegistry(AssetManager& assets, vulchovy::render::Renderer& renderer)
        : assets_(assets),
          renderer_(renderer) {}

GPUResourceRegistry::~GPUResourceRegistry() { clear(); }

vulchovy::render::MeshHandle GPUResourceRegistry::resolve(MeshAssetID id) {
    return resolve_entry(
            meshes_, id, "mesh", "Upload mesh",
            [this, id] { return assets_.load_mesh(id); },
            [this](const auto& data) { return renderer_.create_mesh(data); },
            [](auto source, auto handle) { return MeshEntry{ std::move(source), handle }; },
            [this](auto handle) { renderer_.destroy_mesh(handle); });
}

const vulchovy::render::MeshData* GPUResourceRegistry::find_mesh_data(MeshAssetID id) const {
    const auto it = meshes_.find(id);
    return it != meshes_.end() ? it->second.source_.get() : nullptr;
}

vulchovy::render::MaterialHandle GPUResourceRegistry::resolve(MaterialAssetID id) {
    auto source = assets_.load_material(id);
    if (!source) {
        invalidate(id);
        return {};
    }

    const auto resolve_tex = [this](TextureAssetID tex_id) -> vulchovy::render::TextureHandle {
        return tex_id.is_nil() ? vulchovy::render::TextureHandle{} : resolve(tex_id);
    };
    const std::array<vulchovy::render::TextureHandle, 5> resolved_textures{
        resolve_tex(source->base_color_texture_),
        resolve_tex(source->metallic_roughness_texture_),
        resolve_tex(source->normal_texture_),
        resolve_tex(source->occlusion_texture_),
        resolve_tex(source->emissive_texture_),
    };

    const vulchovy::render::Material gpu_mat{
        .base_color_factor_          = source->base_color_factor_,
        .metallic_factor_            = source->metallic_factor_,
        .roughness_factor_           = source->roughness_factor_,
        .normal_scale_               = source->normal_scale_,
        .occlusion_strength_         = source->occlusion_strength_,
        .emissive_factor_            = source->emissive_factor_,
        .base_color_texture_         = resolved_textures[0],
        .metallic_roughness_texture_ = resolved_textures[1],
        .normal_texture_             = resolved_textures[2],
        .occlusion_texture_          = resolved_textures[3],
        .emissive_texture_           = resolved_textures[4],
        .alpha_mode_                 = source->alpha_mode_,
        .alpha_cutoff_               = source->alpha_cutoff_,
        .double_sided_               = source->double_sided_,
    };

    if (const auto it = materials_.find(id); it != materials_.end()) {
        if (it->second.source_ == source && it->second.textures_ == resolved_textures) {
            return it->second.handle_;
        }
        renderer_.update_material(it->second.handle_, gpu_mat);
        it->second.source_   = std::move(source);
        it->second.textures_ = resolved_textures;
        base::log::debug("[asset][gpu] updated cached material {} (handle {})", id.to_string(), it->second.handle_.value_);
        return it->second.handle_;
    }

    VULCAL_PROFILE_SCOPE_NAMED("Upload material");
    const auto handle = renderer_.create_material(gpu_mat);
    try {
        materials_.emplace(id, MaterialEntry{ std::move(source), resolved_textures, handle });
    } catch (...) {
        renderer_.destroy_material(handle);
        throw;
    }
    base::log::debug("[asset][gpu] cached material {} as handle {}", id.to_string(), handle.value_);
    return handle;
}

vulchovy::render::TextureHandle GPUResourceRegistry::resolve(TextureAssetID id) {
    return resolve_entry(
            textures_, id, "texture", "Upload texture",
            [this, id] { return assets_.load_texture(id); },
            [this](const auto& data) { return renderer_.create_texture(data); },
            [](auto source, auto handle) { return TextureEntry{ std::move(source), handle }; },
            [this](auto handle) { renderer_.destroy_texture(handle); });
}

vulchovy::render::TextureHandle GPUResourceRegistry::resolve(FontAssetID id) {
    return resolve_entry(
            fonts_, id, "font", "Upload font atlas",
            [this, id] { return assets_.load_font(id); },
            [this](const auto& data) { return renderer_.create_texture(data.atlas_texture_); },
            [](auto source, auto handle) { return FontEntry{ std::move(source), handle }; },
            [this](auto handle) { renderer_.destroy_texture(handle); });
}

const FontData* GPUResourceRegistry::find_font_data(FontAssetID id) const {
    const auto it = fonts_.find(id);
    return it != fonts_.end() ? it->second.source_.get() : nullptr;
}

void GPUResourceRegistry::invalidate(MeshAssetID id) {
    invalidate_entry(meshes_, id, "mesh", [this](auto handle) { renderer_.destroy_mesh(handle); });
}

void GPUResourceRegistry::invalidate(MaterialAssetID id) {
    invalidate_entry(materials_, id, "material", [this](auto handle) { renderer_.destroy_material(handle); });
}

void GPUResourceRegistry::invalidate(TextureAssetID id) {
    invalidate_entry(textures_, id, "texture", [this](auto handle) { renderer_.destroy_texture(handle); });
}

void GPUResourceRegistry::invalidate(FontAssetID id) {
    invalidate_entry(fonts_, id, "font", [this](auto handle) { renderer_.destroy_texture(handle); });
}

void GPUResourceRegistry::clear() {
    if (!meshes_.empty() || !materials_.empty() || !textures_.empty() || !fonts_.empty()) {
        base::log::debug("[asset][gpu] releasing GPU cache ({} meshes, {} materials, {} textures, {} fonts)",
                          meshes_.size(), materials_.size(), textures_.size(), fonts_.size());
    }

    release_all(meshes_,    [this](auto handle) { renderer_.destroy_mesh(handle);     });
    release_all(textures_,  [this](auto handle) { renderer_.destroy_texture(handle);  });
    release_all(fonts_,     [this](auto handle) { renderer_.destroy_texture(handle);  });
    release_all(materials_, [this](auto handle) { renderer_.destroy_material(handle); });
}

} // namespace vulcal::asset
