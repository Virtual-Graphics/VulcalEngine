#include "asset_import/meta_data.h"

#include "base/logger.h"
#include "base/path_utils.h"
#include "base/string_utils.h"

#include <fstream>
#include <stdexcept>
#include <string>
#include <yaml-cpp/yaml.h>

namespace apps::asset_import {

const char* type_name(vulcal::asset::AssetType type) {
    switch (type) {
        case vulcal::asset::AssetType::Mesh:
            return "mesh";
        case vulcal::asset::AssetType::Material:
            return "material";
        case vulcal::asset::AssetType::Texture:
            return "texture";
        case vulcal::asset::AssetType::Prefab:
            return "prefab";
        case vulcal::asset::AssetType::Audio:
            return "audio";
        case vulcal::asset::AssetType::Font:
            return "font";
    }
    throw std::invalid_argument("Unsupported asset type");
}

vulcal::asset::AssetType parse_asset_type(const std::string& type, const std::filesystem::path& path) {
    if (type == "mesh") return vulcal::asset::AssetType::Mesh;
    if (type == "material") return vulcal::asset::AssetType::Material;
    if (type == "texture") return vulcal::asset::AssetType::Texture;
    if (type == "prefab") return vulcal::asset::AssetType::Prefab;
    if (type == "audio") return vulcal::asset::AssetType::Audio;
    if (type == "font") return vulcal::asset::AssetType::Font;
    throw std::runtime_error("Unsupported asset type in metadata: " + path.string());
}

std::filesystem::path metadata_path(const std::filesystem::path& source_file) {
    auto path = source_file;
    path += ".meta";
    return path;
}

Metadata read_metadata(const std::filesystem::path& metadata_file_path) {
    base::log::debug("[asset][metadata] reading {}", metadata_file_path.string());
    try {
        const auto metadata = YAML::LoadFile(metadata_file_path.string());
        if (!metadata.IsMap()) {
            throw std::runtime_error("Unsupported asset metadata: " + metadata_file_path.string());
        }

        const auto version = metadata["format_version"].as<std::uint32_t>();
        if (version != metadata_format_version) {
            throw std::runtime_error("Unsupported asset metadata version: " + metadata_file_path.string());
        }

        const base::UUID id{ metadata["id"].as<std::uint64_t>() };
        if (id.is_nil()) {
            throw std::runtime_error("Asset metadata has an empty ID: " + metadata_file_path.string());
        }

        const auto type = parse_asset_type(metadata["type"].as<std::string>(), metadata_file_path);
        Metadata result{ version, id, type, {} };
        if (const auto subs = metadata["sub_assets"]) {
            if (!subs.IsMap()) {
                throw std::runtime_error("Asset metadata sub_assets must be a map: " + metadata_file_path.string());
            }
            for (const auto& entry: subs) {
                const auto key = entry.first.as<std::string>();
                const auto& val = entry.second;
                const base::UUID sub_id{ val["id"].as<std::uint64_t>() };
                if (sub_id.is_nil()) {
                    throw std::runtime_error("Sub-asset metadata has an empty ID: " + key);
                }
                const auto sub_type = parse_asset_type(val["type"].as<std::string>(), metadata_file_path);
                result.sub_assets.emplace(key, SubAssetMetadata{ sub_id, sub_type });
            }
        }
        base::log::debug(
            "[asset][metadata] read {} asset {} from {} (version {}, {} sub-assets)",
            type_name(type),
            id.to_string(),
            metadata_file_path.string(),
            version,
            result.sub_assets.size()
        );

        return result;
    } catch (const YAML::Exception& error) {
        throw std::runtime_error("Invalid asset metadata " + metadata_file_path.string() + ": " + error.what());
    }
}

void write_metadata(const std::filesystem::path& metadata_file_path, const Metadata& metadata) {
    if (metadata.format_version != metadata_format_version) {
        throw std::invalid_argument("Cannot write unsupported asset metadata version");
    }
    const auto type = type_name(metadata.type);
    base::log::debug(
        "[asset][metadata] writing {} asset {} to {} (version {})",
        type,
        metadata.id.to_string(), 
        metadata_file_path.string(), 
        metadata.format_version
    );
    
    YAML::Emitter output;
    output << YAML::BeginMap;
    output << YAML::Key << "format_version" << YAML::Value << metadata.format_version;
    output << YAML::Key << "id" << YAML::Value << metadata.id.value();
    output << YAML::Key << "type" << YAML::Value << type;
    if (!metadata.sub_assets.empty()) {
        output << YAML::Key << "sub_assets" << YAML::Value << YAML::BeginMap;
        for (const auto& [key, sub]: metadata.sub_assets) {
            output << YAML::Key << key << YAML::Value << YAML::BeginMap;
            output << YAML::Key << "id" << YAML::Value << sub.id.value();
            output << YAML::Key << "type" << YAML::Value << type_name(sub.type);
            output << YAML::EndMap;
        }
        output << YAML::EndMap;
    }
    output << YAML::EndMap;

    std::ofstream file(metadata_file_path, std::ios::binary | std::ios::trunc);
    if (!file) {
        throw std::runtime_error("Could not create asset metadata: " + metadata_file_path.string());
    }

    file << output.c_str();
    if (!file) {
        throw std::runtime_error("Could not write asset metadata: " + metadata_file_path.string());
    }
}

// 返回源文件对应的 Metadata，如果不存在则返回一个新的 Metadata 对象
Metadata metadata_for_source(const std::filesystem::path& source_file, vulcal::asset::AssetType expected_type) {
    const auto path     = metadata_path(source_file);
    const auto metadata = std::filesystem::exists(path) ? read_metadata(path) : Metadata{ .id = base::UUID::generate(), .type = expected_type };
    
    if (metadata.type != expected_type) {
        throw std::invalid_argument("Asset metadata type does not match source file: " + path.string());
    }

    return metadata;
}

base::UUID sub_asset_id(Metadata& metadata, const std::string& key, vulcal::asset::AssetType type) {
    if (const auto it = metadata.sub_assets.find(key); it != metadata.sub_assets.end()) {
        if (it->second.type != type) {
            throw std::invalid_argument("Sub-asset type mismatch for key '" + key + "'");
        }
        return it->second.id;
    }
    const auto id = base::UUID::generate();
    metadata.sub_assets.emplace(key, SubAssetMetadata{ id, type });
    return id;
}

void validate_source_file(
    const std::filesystem::path& source_file, 
    const std::filesystem::path& project_directory,
    const std::string& extension, 
    const std::string& asset_name
) {
    std::error_code error;
    if (!std::filesystem::is_regular_file(source_file, error) || error) {
        throw std::invalid_argument(asset_name + " source file does not exist: " + source_file.string());
    }

    const auto actual_extension = base::lowercase_extension(source_file);
    if (actual_extension != extension) {
        throw std::invalid_argument("Only " + extension + " files can be imported as " + asset_name + " assets");
    }

    if (!base::is_within(source_file, project_directory)) {
        throw std::invalid_argument("Import source must be inside the project directory");
    }
}

} // namespace apps::asset_import
