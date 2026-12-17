#include "asset/asset_manager.h"
#include "asset/builtin_meshes.h"
#include "asset/res/material_asset.h"
#include "asset/res/mesh_asset.h"
#include "asset/res/texture_asset.h"
#include "base/binary_io.h"
#include "resource/directory_provider.h"

#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <utility>

namespace {

void write_material_file(const std::filesystem::path& path, const vulcal::asset::MaterialData& material) {
    vulcal::asset::MaterialAsset::write(path, material);
}

void write_texture_file(const std::filesystem::path& path, std::uint8_t red, std::uint8_t alpha) {
    vulchovy::render::TextureData tex;
    tex.width_  = 1;
    tex.height_ = 1;
    tex.format_ = vulchovy::render::TextureFormat::RGBA8_SRGB;
    tex.pixels_ = { red, 0, 0, alpha };
    vulcal::asset::TextureAsset::write(path, tex);
}

class AssetManagerTest : public testing::Test {
protected:
    void SetUp() override {
        directory_ = std::filesystem::temp_directory_path() / ("vulcal_assets_" + base::UUID::generate().to_string());
        std::filesystem::create_directories(directory_);
    }

    void TearDown() override { std::filesystem::remove_all(directory_); }

    void write_mesh(const std::filesystem::path& directory, vulcal::asset::MeshAssetID id, float x) {
        std::filesystem::create_directories(directory);
        vulchovy::render::MeshData mesh;
        mesh.vertices_ = { { { x, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f } } };
        mesh.indices_  = { 0 };
        vulcal::asset::MeshAsset::write(directory / (id.to_string() + ".vmesh"), mesh);
    }

    std::filesystem::path directory_;
};

TEST_F(AssetManagerTest, ReusesLoadedDataUntilInvalidated) {
    const vulcal::asset::MeshAssetID id{ 1 };
    write_mesh(directory_, id, 1.0f);
    vulcal::asset::AssetManager assets(directory_);
    const auto first = assets.load_mesh(id);
    ASSERT_TRUE(first);
    EXPECT_FLOAT_EQ(first->vertices_[0].position.x, 1.0f);

    write_mesh(directory_, id, 2.0f);
    EXPECT_EQ(assets.load_mesh(id), first);
    assets.invalidate(id);
    const auto second = assets.load_mesh(id);
    ASSERT_TRUE(second);
    EXPECT_NE(second, first);
    EXPECT_FLOAT_EQ(second->vertices_[0].position.x, 2.0f);
    EXPECT_FLOAT_EQ(first->vertices_[0].position.x, 1.0f);
}

TEST_F(AssetManagerTest, MissingMeshCanBeRetriedAfterInvalidation) {
    const vulcal::asset::MeshAssetID id{ 2 };
    vulcal::asset::AssetManager assets(directory_);
    EXPECT_FALSE(assets.load_mesh(id));
    write_mesh(directory_, id, 3.0f);
    EXPECT_FALSE(assets.load_mesh(id));

    assets.invalidate(id);
    const auto mesh = assets.load_mesh(id);
    ASSERT_TRUE(mesh);
    EXPECT_FLOAT_EQ(mesh->vertices_[0].position.x, 3.0f);
}

TEST_F(AssetManagerTest, ChangingDirectoryDropsCachedDataAndFailures) {
    const vulcal::asset::MeshAssetID loaded{ 1 }, missing{ 2 };
    const vulcal::asset::MaterialAssetID loaded_material{ 3 };
    const auto other = directory_ / "other";
    write_mesh(directory_, loaded, 1.0f);
    write_mesh(other, loaded, 2.0f);
    write_mesh(other, missing, 3.0f);
    vulcal::asset::MaterialData first_material;
    first_material.roughness_factor_ = 0.25f;
    write_material_file(directory_ / (loaded_material.to_string() + ".vmatc"), first_material);
    vulcal::asset::MaterialData second_material;
    second_material.roughness_factor_ = 0.75f;
    write_material_file(other / (loaded_material.to_string() + ".vmatc"), second_material);
    vulcal::asset::AssetManager assets(directory_);
    const auto old = assets.load_mesh(loaded);
    ASSERT_TRUE(old);
    EXPECT_FALSE(assets.load_mesh(missing));
    const auto old_material = assets.load_material(loaded_material);
    ASSERT_TRUE(old_material);
    EXPECT_FLOAT_EQ(old_material->roughness_factor_, 0.25f);

    assets.set_library(other);
    const auto replacement = assets.load_mesh(loaded);
    ASSERT_TRUE(replacement);
    EXPECT_FLOAT_EQ(replacement->vertices_[0].position.x, 2.0f);
    EXPECT_TRUE(assets.load_mesh(missing));
    const auto replacement_material = assets.load_material(loaded_material);
    ASSERT_TRUE(replacement_material);
    EXPECT_FLOAT_EQ(replacement_material->roughness_factor_, 0.75f);
    EXPECT_FLOAT_EQ(old->vertices_[0].position.x, 1.0f);
    EXPECT_FLOAT_EQ(old_material->roughness_factor_, 0.25f);
}

TEST_F(AssetManagerTest, InvalidatingOneCategoryKeepsOthersWithTheSameNumericId) {
    const vulcal::asset::MeshAssetID mesh_id{ 7 };
    const vulcal::asset::MaterialAssetID material_id{ 7 };
    const vulcal::asset::TextureAssetID texture_id{ 7 };
    write_mesh(directory_, mesh_id, 1.0f);
    write_material_file(directory_ / (material_id.to_string() + ".vmatc"), {});
    write_texture_file(directory_ / (texture_id.to_string() + ".vtex"), 10, 255);

    vulcal::asset::AssetManager assets(directory_);
    auto mesh     = assets.load_mesh(mesh_id);
    auto material = assets.load_material(material_id);
    auto texture  = assets.load_texture(texture_id);
    ASSERT_TRUE(mesh);
    ASSERT_TRUE(material);
    ASSERT_TRUE(texture);

    assets.invalidate(mesh_id);
    const auto new_mesh = assets.load_mesh(mesh_id);
    ASSERT_TRUE(new_mesh);
    EXPECT_NE(new_mesh, mesh);
    mesh = new_mesh;
    EXPECT_EQ(assets.load_material(material_id), material);
    EXPECT_EQ(assets.load_texture(texture_id), texture);

    assets.invalidate(material_id);
    const auto new_material = assets.load_material(material_id);
    ASSERT_TRUE(new_material);
    EXPECT_NE(new_material, material);
    material = new_material;
    EXPECT_EQ(assets.load_mesh(mesh_id), mesh);
    EXPECT_EQ(assets.load_texture(texture_id), texture);

    assets.invalidate(texture_id);
    const auto new_texture = assets.load_texture(texture_id);
    ASSERT_TRUE(new_texture);
    EXPECT_NE(new_texture, texture);
    EXPECT_EQ(assets.load_mesh(mesh_id), mesh);
    EXPECT_EQ(assets.load_material(material_id), material);
}

TEST_F(AssetManagerTest, InvalidatingOneCategoryKeepsOtherCachedFailuresWithTheSameNumericId) {
    const vulcal::asset::MeshAssetID mesh_id{ 7 };
    const vulcal::asset::MaterialAssetID material_id{ 7 };
    const vulcal::asset::TextureAssetID texture_id{ 7 };
    vulcal::asset::AssetManager assets(directory_);
    EXPECT_FALSE(assets.load_mesh(mesh_id));
    EXPECT_FALSE(assets.load_material(material_id));
    EXPECT_FALSE(assets.load_texture(texture_id));

    write_mesh(directory_, mesh_id, 1.0f);
    write_material_file(directory_ / (material_id.to_string() + ".vmatc"), {});
    write_texture_file(directory_ / (texture_id.to_string() + ".vtex"), 10, 255);
    assets.invalidate(mesh_id);
    EXPECT_TRUE(assets.load_mesh(mesh_id));
    EXPECT_FALSE(assets.load_material(material_id));
    EXPECT_FALSE(assets.load_texture(texture_id));

    assets.invalidate(material_id);
    EXPECT_TRUE(assets.load_material(material_id));
    EXPECT_FALSE(assets.load_texture(texture_id));
    assets.invalidate(texture_id);
    EXPECT_TRUE(assets.load_texture(texture_id));
}

TEST(AssetManager, RegistersProceduralDataWithoutRenderer) {
    vulcal::asset::AssetManager assets;
    vulchovy::render::MeshData mesh;
    mesh.vertices_.push_back({
        { 4.0f, 0.0f, 0.0f },
        { 0.0f, 1.0f, 0.0f }
    });
    mesh.indices_      = { 0 };
    const auto mesh_id = assets.add_mesh(std::move(mesh));
    vulcal::asset::MaterialData material;
    material.roughness_factor_ = 0.35f;
    const auto material_id = assets.add_material(material);
    vulchovy::render::TextureData texture;
    texture.width_        = 1;
    texture.height_       = 1;
    texture.pixels_       = { 10, 20, 30, 40 };
    const auto texture_id = assets.add_texture(std::move(texture));

    EXPECT_FALSE(mesh_id.is_nil());
    EXPECT_FALSE(material_id.is_nil());
    EXPECT_FALSE(texture_id.is_nil());
    const auto loaded = assets.load_mesh(mesh_id);
    ASSERT_TRUE(loaded);
    EXPECT_FLOAT_EQ(loaded->vertices_[0].position.x, 4.0f);
    const auto loaded_material = assets.load_material(material_id);
    ASSERT_TRUE(loaded_material);
    EXPECT_FLOAT_EQ(loaded_material->roughness_factor_, 0.35f);
    const auto loaded_texture = assets.load_texture(texture_id);
    ASSERT_TRUE(loaded_texture);
    EXPECT_EQ(loaded_texture->pixels_, (std::vector<std::uint8_t>{ 10, 20, 30, 40 }));
}

TEST_F(AssetManagerTest, LoadsCookedAssetsThroughResourceProvider) {
    const vulcal::asset::MeshAssetID id{ 71 };
    write_mesh(directory_, id, 4.0f);
    auto resources = std::make_shared<vulcal::resource::DirectoryProvider>(directory_);
    vulcal::asset::AssetManager assets(resources);

    const auto mesh = assets.load_mesh(id);
    ASSERT_TRUE(mesh);
    ASSERT_EQ(mesh->vertices_.size(), 1u);
    EXPECT_FLOAT_EQ(mesh->vertices_[0].position.x, 4.0f);
}

TEST(AssetManager, SharesDefaultMaterialOnlyForNilId) {
    vulcal::asset::AssetManager assets;
    const auto first = assets.load_material({});
    ASSERT_TRUE(first);
    EXPECT_EQ(assets.load_material({}), first);
    EXPECT_FALSE(assets.load_material(vulcal::asset::MaterialAssetID{ 123 }));
    EXPECT_FALSE(assets.load_mesh({}));
}

TEST_F(AssetManagerTest, LoadsCompiledMaterialCachesUntilInvalidated) {
    const vulcal::asset::MaterialAssetID id{ 31 };
    const auto path = directory_ / (id.to_string() + ".vmatc");

    vulcal::asset::MaterialData material;
    material.base_color_factor_ = { 0.2f, 0.3f, 0.4f, 1.0f };
    write_material_file(path, material);

    vulcal::asset::AssetManager assets(directory_);
    const auto first = assets.load_material(id);
    ASSERT_TRUE(first);
    EXPECT_EQ(first->base_color_factor_, material.base_color_factor_);

    material.base_color_factor_ = { 0.7f, 0.6f, 0.5f, 1.0f };
    write_material_file(path, material);
    EXPECT_EQ(assets.load_material(id), first);

    assets.invalidate(id);
    const auto second = assets.load_material(id);
    ASSERT_TRUE(second);
    EXPECT_NE(second, first);
    EXPECT_EQ(second->base_color_factor_, material.base_color_factor_);
}

TEST_F(AssetManagerTest, MissingMaterialCanBeRetriedAfterInvalidation) {
    const vulcal::asset::MaterialAssetID id{ 32 };
    vulcal::asset::AssetManager assets(directory_);

    EXPECT_FALSE(assets.load_material(id));
    vulcal::asset::MaterialData material;
    material.roughness_factor_ = 0.65f;
    write_material_file(directory_ / (id.to_string() + ".vmatc"), material);
    EXPECT_FALSE(assets.load_material(id));

    assets.invalidate(id);
    const auto loaded = assets.load_material(id);
    ASSERT_TRUE(loaded);
    EXPECT_FLOAT_EQ(loaded->roughness_factor_, 0.65f);
}

TEST_F(AssetManagerTest, LoadsCompiledTextureCachesUntilInvalidated) {
    const vulcal::asset::TextureAssetID id{ 41 };
    const auto path = directory_ / (id.to_string() + ".vtex");
    write_texture_file(path, 10, 255);

    vulcal::asset::AssetManager assets(directory_);
    const auto first = assets.load_texture(id);
    ASSERT_TRUE(first);
    EXPECT_EQ(first->pixels_[0], 10);

    write_texture_file(path, 20, 128);
    EXPECT_EQ(assets.load_texture(id), first);

    assets.invalidate(id);
    const auto second = assets.load_texture(id);
    ASSERT_TRUE(second);
    EXPECT_NE(second, first);
    EXPECT_EQ(second->pixels_[0], 20);
    EXPECT_EQ(second->pixels_[3], 128);
}

TEST_F(AssetManagerTest, MissingTextureCanBeRetriedAfterInvalidation) {
    const vulcal::asset::TextureAssetID id{ 42 };
    vulcal::asset::AssetManager assets(directory_);
    EXPECT_FALSE(assets.load_texture(id));

    write_texture_file(directory_ / (id.to_string() + ".vtex"), 30, 255);
    EXPECT_FALSE(assets.load_texture(id));

    assets.invalidate(id);
    const auto loaded = assets.load_texture(id);
    ASSERT_TRUE(loaded);
    EXPECT_EQ(loaded->pixels_[0], 30);
}

TEST(AssetManager, InvalidatingOneAssetKeepsOthersAndClearReleasesRegisteredData) {
    vulcal::asset::AssetManager assets;
    const auto first    = assets.add_mesh({});
    const auto second   = assets.add_mesh({});
    const auto material = assets.add_material({});
    const auto retained = assets.load_mesh(second);
    assets.invalidate(first);
    EXPECT_FALSE(assets.load_mesh(first));
    EXPECT_EQ(assets.load_mesh(second), retained);
    EXPECT_TRUE(assets.load_material(material));

    assets.clear();
    EXPECT_FALSE(assets.load_mesh(second));
    EXPECT_FALSE(assets.load_material(material));
    EXPECT_TRUE(retained);
}

TEST(AssetManager, LoadsAndCachesBuiltinPrimitiveMeshesWithoutProvider) {
    vulcal::asset::AssetManager assets;
    for (const auto type: vulcal::asset::kBuiltinMeshTypes) {
        const auto id = vulcal::asset::builtin_mesh_id(type);
        EXPECT_FALSE(id.is_nil());
        EXPECT_EQ(vulcal::asset::find_builtin_mesh_type(id), type);

        const auto mesh = assets.load_mesh(id);
        ASSERT_TRUE(mesh);
        EXPECT_EQ(assets.load_mesh(id), mesh);
        EXPECT_FALSE(mesh->vertices_.empty());
        EXPECT_FALSE(mesh->indices_.empty());
        EXPECT_EQ(mesh->indices_.size() % 3u, 0u);
        ASSERT_EQ(mesh->submeshes_.size(), 1u);
        EXPECT_EQ(mesh->submeshes_[0].index_offset_, 0u);
        EXPECT_EQ(mesh->submeshes_[0].index_count_, mesh->indices_.size());

        for (const auto idx: mesh->indices_) {
            EXPECT_LT(idx, mesh->vertices_.size());
        }
        for (const auto& v: mesh->vertices_) {
            EXPECT_NEAR(glm::length(v.normal), 1.0f, 1e-4f);
            EXPECT_NEAR(glm::length(glm::vec3{ v.tangent }), 1.0f, 1e-4f);
        }
        EXPECT_LE(mesh->bounds_min_.x, mesh->bounds_max_.x);
        EXPECT_LE(mesh->bounds_min_.y, mesh->bounds_max_.y);
        EXPECT_LE(mesh->bounds_min_.z, mesh->bounds_max_.z);
    }

    assets.clear();
    EXPECT_TRUE(assets.load_mesh(vulcal::asset::builtin_mesh_id(vulcal::asset::BuiltinMeshType::Cube)));
}

} // namespace
