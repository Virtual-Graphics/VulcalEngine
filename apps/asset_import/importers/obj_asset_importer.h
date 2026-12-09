#pragma once

#include "asset/asset_id.h"

#include <filesystem>

namespace apps::asset_import {

class ObjAssetImporter {
public:
    static vulcal::asset::MeshAssetID import(
        const std::filesystem::path& source_file, 
        const std::filesystem::path& project_dir,
        const std::filesystem::path& runtime_asset_dir
    );
};

} // namespace apps::asset_import
