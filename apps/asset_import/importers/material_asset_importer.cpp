#include "asset_import/importers/material_asset_importer.h"

#include "asset/res/material_asset.h"
#include "asset/asset_library.h"
#include "asset_import/meta_data.h"
#include "base/logger.h"
#include "base/yaml.h"
#include "base/string_utils.h"

#include <stdexcept>
#include <string>
#include <yaml-cpp/yaml.h>

namespace apps::asset_import {
namespace {

constexpr std::uint32_t source_format_version = 1;

vulchovy::render::Material read_source(const std::filesystem::path& path) {
    try {
        if (!std::filesystem::exists(path) || !std::filesystem::is_regular_file(path)) {
            throw std::runtime_error(path.string() + " does not exist or is not a regular file");
        }
        const auto root = YAML::LoadFile(path.string());
        if (!root.IsMap() || !root["format_version"] ||
            root["format_version"].as<std::uint32_t>() != source_format_version) {
            throw std::runtime_error("Unsupported material source file: " + path.string());
        }

        vulchovy::render::Material material;
        if (root["albedo"]) material.albedo_       = base::yaml::read_vec<3>(root, "albedo");
        if (root["metallic"]) material.metallic_   = root["metallic"].as<float>();
        if (root["roughness"]) material.roughness_ = root["roughness"].as<float>();
        if (root["ao"]) material.ao_               = root["ao"].as<float>();
        if (root["emissive"]) material.emissive_   = base::yaml::read_vec<3>(root, "emissive");
        
        return material;
    } catch (const YAML::Exception& error) {
        throw std::runtime_error("Invalid material source " + path.string() + ": " + error.what());
    }
}

} // namespace

vulcal::asset::MaterialAssetID MaterialAssetImporter::import(
    const std::filesystem::path& source_file,                             
    const std::filesystem::path& project_dir,                                  
    const std::filesystem::path& runtime_asset_dir
) {
    base::log::debug(
        "[asset][import][material] importing {} (project: {}, runtime: {})", 
        source_file.string(), 
        project_dir.string(),
        runtime_asset_dir.string()
    );

    const auto extension = base::lowercase_extension(source_file);
    if (extension != ".vmat") {
        throw std::invalid_argument("Unsupported material source extension: " + extension);
    }
    validate_source_file(source_file, project_dir, ".vmat", "material");

    const auto material     = read_source(source_file);
    const auto meta_path    = metadata_path(source_file);
    const auto metadata     = metadata_for_source(source_file, vulcal::asset::AssetType::Material);
    
    const vulcal::asset::MaterialAssetID id{ metadata.id };
    std::filesystem::create_directories(runtime_asset_dir);
    const auto runtime_asset_path = vulcal::asset::AssetLibrary{ runtime_asset_dir }.material_path(id);
    vulcal::asset::MaterialAsset::write(runtime_asset_path, material);

    const auto has_metadata = std::filesystem::exists(meta_path);
    if (!has_metadata) { 
        write_metadata(meta_path, metadata);
    }

    base::log::info(
        "[asset][import][material] {} {} as asset {} -> {}", 
        has_metadata ? "reimported" : "imported",
        source_file.string(),
        id.to_string(),
        runtime_asset_path.string()
    );
    return id;
}

} // namespace apps::asset_import
