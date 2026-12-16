#include "asset/res/material_asset.h"

#include "base/binary_io.h"
#include "base/uuid.h"
#include "resource/directory_provider.h"

#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <limits>
#include <stdexcept>

namespace {

class MaterialAssetTest : public testing::Test {
protected:
    void SetUp() override {
        directory_ = std::filesystem::temp_directory_path() / ("vulcal_material_io_" + base::UUID::generate().to_string());
        std::filesystem::create_directories(directory_);
    }

    void TearDown() override { std::filesystem::remove_all(directory_); }

    std::filesystem::path directory_;
};

TEST_F(MaterialAssetTest, WritesReadableMaterialWithoutAssetPipeline) {
    const auto path = directory_ / "generated" / "surface.vmatc";
    vulcal::asset::MaterialData material;
    material.base_color_factor_          = { 0.2f, 0.3f, 0.4f, 0.75f };
    material.metallic_factor_            = 0.8f;
    material.roughness_factor_           = 0.25f;
    material.normal_scale_               = 0.7f;
    material.occlusion_strength_         = 0.9f;
    material.emissive_factor_            = { 1.5f, 0.5f, 0.1f };
    material.base_color_texture_         = vulcal::asset::TextureAssetID{ 11 };
    material.metallic_roughness_texture_ = vulcal::asset::TextureAssetID{ 22 };
    material.normal_texture_             = vulcal::asset::TextureAssetID{ 33 };
    material.occlusion_texture_          = vulcal::asset::TextureAssetID{ 44 };
    material.emissive_texture_           = vulcal::asset::TextureAssetID{ 55 };
    material.alpha_mode_                 = vulchovy::render::AlphaMode::Mask;
    material.alpha_cutoff_               = 0.35f;
    material.double_sided_               = true;

    vulcal::asset::MaterialAsset::write(path, material);
    const auto loaded = vulcal::asset::MaterialAsset::read(path);

    EXPECT_EQ(loaded, material);
}

TEST_F(MaterialAssetTest, ReadsMaterialFromProviderBytes) {
    const auto path = directory_ / "surface.vmatc";
    vulcal::asset::MaterialData material;
    material.base_color_factor_ = { 0.2f, 0.3f, 0.4f, 1.0f };
    material.roughness_factor_  = 0.3f;
    vulcal::asset::MaterialAsset::write(path, material);
    const vulcal::resource::DirectoryProvider resources(directory_);

    const auto bytes = resources.read_binary("surface.vmatc");
    const auto loaded = vulcal::asset::MaterialAsset::read(bytes);
    EXPECT_EQ(loaded.base_color_factor_, material.base_color_factor_);
    EXPECT_FLOAT_EQ(loaded.roughness_factor_, material.roughness_factor_);
}

TEST_F(MaterialAssetTest, RejectsUnsupportedVersion) {
    const auto path = directory_ / "surface.vmatc";
    vulcal::asset::MaterialData material;
    vulcal::asset::MaterialAsset::write(path, material);
    {
        std::fstream file(path, std::ios::binary | std::ios::in | std::ios::out);
        file.seekp(8);
        base::binary::write_u32_le(file, 99);
    }

    EXPECT_THROW(vulcal::asset::MaterialAsset::read(path), std::runtime_error);
}

TEST_F(MaterialAssetTest, RejectsInvalidMaterialBeforeOverwritingFile) {
    const auto path = directory_ / "surface.vmatc";
    vulcal::asset::MaterialData material;
    material.roughness_factor_ = 0.4f;
    vulcal::asset::MaterialAsset::write(path, material);

    auto invalid              = material;
    invalid.roughness_factor_ = std::numeric_limits<float>::infinity();
    EXPECT_THROW(vulcal::asset::MaterialAsset::write(path, invalid), std::invalid_argument);

    const auto loaded = vulcal::asset::MaterialAsset::read(path);
    EXPECT_FLOAT_EQ(loaded.roughness_factor_, 0.4f);
}

} // namespace
