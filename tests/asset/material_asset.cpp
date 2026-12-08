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
    vulchovy::render::Material material;
    material.albedo_    = { 0.2f, 0.3f, 0.4f };
    material.metallic_  = 0.8f;
    material.roughness_ = 0.25f;
    material.ao_        = 0.9f;
    material.emissive_  = { 1.5f, 0.5f, 0.1f };

    vulcal::asset::MaterialAsset::write(path, material);
    const auto loaded = vulcal::asset::MaterialAsset::read(path);

    EXPECT_EQ(loaded.albedo_, material.albedo_);
    EXPECT_FLOAT_EQ(loaded.metallic_, material.metallic_);
    EXPECT_FLOAT_EQ(loaded.roughness_, material.roughness_);
    EXPECT_FLOAT_EQ(loaded.ao_, material.ao_);
    EXPECT_EQ(loaded.emissive_, material.emissive_);
}

TEST_F(MaterialAssetTest, ReadsMaterialFromProviderBytes) {
    const auto path = directory_ / "surface.vmatc";
    vulchovy::render::Material material;
    material.albedo_    = { 0.2f, 0.3f, 0.4f };
    material.roughness_ = 0.3f;
    vulcal::asset::MaterialAsset::write(path, material);
    const vulcal::resource::DirectoryProvider resources(directory_);

    const auto bytes = resources.read_binary("surface.vmatc");
    const auto loaded = vulcal::asset::MaterialAsset::read(bytes);
    EXPECT_EQ(loaded.albedo_, material.albedo_);
    EXPECT_FLOAT_EQ(loaded.roughness_, material.roughness_);
}

TEST_F(MaterialAssetTest, RejectsUnsupportedVersion) {
    const auto path = directory_ / "surface.vmatc";
    vulchovy::render::Material material;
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
    vulchovy::render::Material material;
    material.roughness_ = 0.4f;
    vulcal::asset::MaterialAsset::write(path, material);

    auto invalid       = material;
    invalid.roughness_ = std::numeric_limits<float>::infinity();
    EXPECT_THROW(vulcal::asset::MaterialAsset::write(path, invalid), std::invalid_argument);

    const auto loaded = vulcal::asset::MaterialAsset::read(path);
    EXPECT_FLOAT_EQ(loaded.roughness_, 0.4f);
}

} // namespace
