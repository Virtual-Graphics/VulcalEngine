#include "asset_import/asset_importer.h"

#include "base/profiler.h"

#include "asset_import/importers/audio_asset_importer.h"
#include "asset_import/importers/fbx_asset_importer.h"
#include "asset_import/importers/font_asset_importer.h"
#include "asset_import/importers/gltf_asset_importer.h"
#include "asset_import/importers/material_asset_importer.h"
#include "asset_import/importers/obj_asset_importer.h"
#include "asset_import/importers/texture_asset_importer.h"
#include "base/string_utils.h"

#include <stdexcept>
#include <string>

namespace apps::asset_import {

ImportedAssetID AssetImporter::import(
    const std::filesystem::path& source_file, 
    const std::filesystem::path& project_directory,
    const std::filesystem::path& library_directory
) {
    VULCAL_PROFILE_SCOPE();
    const auto extension = base::lowercase_extension(source_file);

    if (extension == ".obj") {
        return ObjAssetImporter::import(source_file, project_directory, library_directory);
    }
    if (extension == ".gltf" || extension == ".glb") {
        return GltfAssetImporter::import(source_file, project_directory, library_directory);
    }
    if (extension == ".fbx") {
        return FbxAssetImporter::import(source_file, project_directory, library_directory);
    }
    if (extension == ".vmat") {
        return MaterialAssetImporter::import(source_file, project_directory, library_directory);
    }
    if (extension == ".png" || extension == ".jpg" || extension == ".jpeg" || extension == ".bmp" || extension == ".tga" || extension == ".hdr" || extension == ".dds") {
        return TextureAssetImporter::import(source_file, project_directory, library_directory);
    }
    if (extension == ".wav" || extension == ".mp3" || extension == ".ogg" || extension == ".flac") {
        return AudioAssetImporter::import(source_file, project_directory, library_directory);
    }
    if (extension == ".ttf" || extension == ".otf") {
        return FontAssetImporter::import(source_file, project_directory, library_directory);
    }
    throw std::invalid_argument("Unsupported asset source extension: " + extension);
}

} // namespace apps::asset_import
