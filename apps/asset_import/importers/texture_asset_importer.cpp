#include "asset_import/importers/texture_asset_importer.h"

#include "asset/asset_library.h"
#include "asset/res/texture_asset.h"
#include "asset_import/loaders/dds_loader.h"
#include "asset_import/loaders/image_loader.h"
#include "asset_import/meta_data.h"
#include "base/logger.h"
#include "base/string_utils.h"

#include <stdexcept>
#include <string>

namespace apps::asset_import {

vulcal::asset::TextureAssetID TextureAssetImporter::import(
    const std::filesystem::path& source_file,                                                
    const std::filesystem::path& project_dir,                                   
    const std::filesystem::path& runtime_asset_dir
) {
    base::log::debug(
        "[asset][import][texture] importing {} (project: {}, runtime: {})", 
        source_file.string(), 
        project_dir.string(),
        runtime_asset_dir.string()
    );

    const auto extension = base::lowercase_extension(source_file);
    if (extension != ".png" && extension != ".jpg" && extension != ".jpeg" && extension != ".bmp" && extension != ".tga" && extension != ".hdr" && extension != ".dds") {
        throw std::invalid_argument("Unsupported texture source extension: " + extension);
    }
    validate_source_file(source_file, project_dir, extension, "texture");

    vulchovy::render::TextureData texture;
    if (extension == ".dds") {
        texture = load_dds_from_file(source_file, true);
    } else {
        const bool is_hdr = (extension == ".hdr");
        const auto image  = is_hdr ? load_hdr_image(source_file, 4) : load_image(source_file, 4);
        if (image.width == 0 || image.height == 0 || image.pixels.empty()) {
            throw std::runtime_error("Texture source contains no image data");
        }
        texture.width_  = image.width;
        texture.height_ = image.height;
        texture.format_ = is_hdr ? vulchovy::render::TextureFormat::RGBA32Float : vulchovy::render::TextureFormat::RGBA8_SRGB;
        texture.pixels_ = image.pixels;
    }

    const auto meta         = metadata_path(source_file);
    const auto metadata     = metadata_for_source(source_file, vulcal::asset::AssetType::Texture);
    const vulcal::asset::TextureAssetID id{ metadata.id };
    
    std::filesystem::create_directories(runtime_asset_dir);
    const auto runtime_file = vulcal::asset::AssetLibrary{ runtime_asset_dir }.texture_path(id);
    vulcal::asset::TextureAsset::write(runtime_file, texture);

    const auto has_metadata = std::filesystem::exists(meta);
    if (!has_metadata) { 
        write_metadata(meta, metadata);
    }

    base::log::info(
        "[asset][import][texture] {} {} as asset {} -> {} ({}x{})", 
        has_metadata ? "reimported" : "imported",
        source_file.string(),
        id.to_string(), 
        runtime_file.string(),
        texture.width_,
        texture.height_
    );
    return id;
}

} // namespace apps::asset_import
