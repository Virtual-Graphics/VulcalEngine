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

vulcal::asset::MaterialData read_source(const std::filesystem::path& path) {
    try {
        if (!std::filesystem::exists(path) || !std::filesystem::is_regular_file(path)) {
            throw std::runtime_error(path.string() + " does not exist or is not a regular file");
        }
        const auto root = YAML::LoadFile(path.string());
        if (!root.IsMap() || !root["format_version"] ||
            root["format_version"].as<std::uint32_t>() != source_format_version) {
            throw std::runtime_error("Unsupported material source file: " + path.string());
        }

        vulcal::asset::MaterialData material;
        if (const auto base = root["base_color_factor"]) {
            if (base.IsSequence() && base.size() == 3) {
                const auto rgb = base::yaml::read_vec<3>(root, "base_color_factor");
                material.base_color_factor_ = glm::vec4{ rgb, 1.0f };
            } else {
                material.base_color_factor_ = base::yaml::read_vec<4>(root, "base_color_factor");
            }
        }
        if (root["metallic_factor"]) material.metallic_factor_       = root["metallic_factor"].as<float>();
        if (root["roughness_factor"]) material.roughness_factor_     = root["roughness_factor"].as<float>();
        if (root["normal_scale"]) material.normal_scale_             = root["normal_scale"].as<float>();
        if (root["occlusion_strength"]) material.occlusion_strength_ = root["occlusion_strength"].as<float>();
        if (root["emissive_factor"]) material.emissive_factor_       = base::yaml::read_vec<3>(root, "emissive_factor");

        if (root["base_color_texture"]) {
            material.base_color_texture_ = vulcal::asset::TextureAssetID{ root["base_color_texture"].as<std::uint64_t>() };
        }
        if (root["metallic_roughness_texture"]) {
            material.metallic_roughness_texture_ =
                    vulcal::asset::TextureAssetID{ root["metallic_roughness_texture"].as<std::uint64_t>() };
        }
        if (root["normal_texture"]) {
            material.normal_texture_ = vulcal::asset::TextureAssetID{ root["normal_texture"].as<std::uint64_t>() };
        }
        if (root["occlusion_texture"]) {
            material.occlusion_texture_ = vulcal::asset::TextureAssetID{ root["occlusion_texture"].as<std::uint64_t>() };
        }
        if (root["emissive_texture"]) {
            material.emissive_texture_ = vulcal::asset::TextureAssetID{ root["emissive_texture"].as<std::uint64_t>() };
        }

        if (const auto mode = root["alpha_mode"]) {
            const auto name = mode.as<std::string>();
            if (name == "opaque") material.alpha_mode_ = vulchovy::render::AlphaMode::Opaque;
            else if (name == "mask") material.alpha_mode_ = vulchovy::render::AlphaMode::Mask;
            else if (name == "blend") material.alpha_mode_ = vulchovy::render::AlphaMode::Blend;
            else throw std::runtime_error("Unsupported material alpha_mode: " + name);
        }
        if (root["alpha_cutoff"]) material.alpha_cutoff_ = root["alpha_cutoff"].as<float>();
        if (root["double_sided"]) material.double_sided_ = root["double_sided"].as<bool>();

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
