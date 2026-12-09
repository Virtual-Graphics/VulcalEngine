#include "asset_import/importers/obj_asset_importer.h"

#include "asset/res/mesh_asset.h"
#include "asset/asset_library.h"
#include "asset_import/meta_data.h"
#include "asset_import/loaders/obj_loader.h"
#include "base/logger.h"
#include "base/string_utils.h"

#include <stdexcept>

namespace apps::asset_import {

vulcal::asset::MeshAssetID ObjAssetImporter::import(
    const std::filesystem::path& source_file,                                             
    const std::filesystem::path& project_dir,                          
    const std::filesystem::path& runtime_asset_dir
) {
    base::log::debug(
        "[asset][import][obj] importing {} (project: {}, runtime: {})", 
        source_file.string(), 
        project_dir.string(),   
        runtime_asset_dir.string()
    );

    const auto extension = base::lowercase_extension(source_file);
    if (extension != ".obj") {
        throw std::invalid_argument("Unsupported OBJ source extension: " + extension);
    }
    validate_source_file(source_file, project_dir, ".obj", "OBJ");

    const auto mesh = OBJImporter::load_obj(source_file);
    if (mesh.vertices_.empty() || mesh.indices_.empty()) {
        throw std::runtime_error("OBJ file contains no renderable mesh data");
    }

    const auto meta_path    = metadata_path(source_file);
    const auto metadata     = metadata_for_source(source_file, vulcal::asset::AssetType::Mesh);

    const vulcal::asset::MeshAssetID id{ metadata.id };
    std::filesystem::create_directories(runtime_asset_dir);
    const auto runtime_file = vulcal::asset::AssetLibrary{ runtime_asset_dir }.mesh_path(id);
    vulcal::asset::MeshAsset::write(runtime_file, mesh);
    
    const auto has_metadata = std::filesystem::exists(meta_path);
    if (!has_metadata) {
        write_metadata(meta_path, metadata);
    }

    base::log::info(
        "[asset][import][obj] {} {} as asset {} -> {} ({} vertices, {} indices)",
        has_metadata ? "reimported" : "imported",
        source_file.string(),
        id.to_string(),
        runtime_file.string(),
        mesh.vertices_.size(),
        mesh.indices_.size()
    );
    return id;
}

} // namespace apps::asset_import
