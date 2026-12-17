#include "asset_import/importers/font_asset_importer.h"

#include "asset/asset_library.h"
#include "asset/res/font_asset.h"
#include "asset_import/meta_data.h"
#include "base/logger.h"
#include "base/string_utils.h"

#include <stdexcept>
#include <string>

namespace apps::asset_import {
namespace {

void validate_font_extension(const std::string& extension) {
    if (extension != ".ttf" && extension != ".otf") {
        throw std::invalid_argument("Unsupported font source extension: " + extension);
    }
}

} // namespace

vulcal::asset::FontAssetID FontAssetImporter::import(
    const std::filesystem::path& source_file,
    const std::filesystem::path& project_dir,
    const std::filesystem::path& runtime_asset_dir,
    float pixel_height
) {
    base::log::debug(
        "[asset][import][font] importing {} (project: {}, runtime: {}, px: {})",
        source_file.string(),
        project_dir.string(),
        runtime_asset_dir.string(),
        pixel_height
    );

    const auto extension = base::lowercase_extension(source_file);
    validate_font_extension(extension);
    validate_source_file(source_file, project_dir, extension, "font");

    const auto font = vulcal::asset::FontAsset::bake_from_ttf_file(source_file, pixel_height);

    const auto meta     = metadata_path(source_file);
    const auto metadata = metadata_for_source(source_file, vulcal::asset::AssetType::Font);
    const vulcal::asset::FontAssetID id{ metadata.id };

    std::filesystem::create_directories(runtime_asset_dir);
    const auto runtime_file = vulcal::asset::AssetLibrary{ runtime_asset_dir }.font_path(id);
    vulcal::asset::FontAsset::write(runtime_file, font);

    const bool has_metadata = std::filesystem::exists(meta);
    if (!has_metadata) {
        write_metadata(meta, metadata);
    }

    base::log::info(
        "[asset][import][font] {} {} as asset {} -> {} ({}x{}, {} glyphs)",
        has_metadata ? "reimported" : "imported",
        source_file.string(),
        id.to_string(),
        runtime_file.string(),
        font.atlas_texture_.width_,
        font.atlas_texture_.height_,
        font.glyphs_.size()
    );
    return id;
}

} // namespace apps::asset_import
