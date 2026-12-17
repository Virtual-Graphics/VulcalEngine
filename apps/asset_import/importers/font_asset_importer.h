#pragma once

#include "asset/asset_id.h"

#include <filesystem>

namespace apps::asset_import {

class FontAssetImporter {
public:
    static vulcal::asset::FontAssetID import(
        const std::filesystem::path& source_file,
        const std::filesystem::path& project_dir,
        const std::filesystem::path& runtime_asset_dir,
        float pixel_height = 64.0f
    );
};

} // namespace apps::asset_import
