#include "asset/asset_library.h"
#include "asset/res/texture_asset.h"
#include "asset_import/asset_importer.h"
#include "asset_import/importers/audio_asset_importer.h"
#include "asset_import/importers/fbx_asset_importer.h"
#include "asset_import/importers/gltf_asset_importer.h"
#include "asset_import/importers/material_asset_importer.h"
#include "asset_import/meta_data.h"
#include "asset_import/importers/obj_asset_importer.h"
#include "asset_import/importers/texture_asset_importer.h"
#include "base/binary_io.h"
#include "scene/scene.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <stdexcept>
#include <string>

namespace {

class TemporaryDirectory {
public:
    TemporaryDirectory() {
        const auto suffix = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
        path_             = std::filesystem::temp_directory_path() / ("vulcal_import_test_" + suffix);
        std::filesystem::create_directories(path_);
    }

    ~TemporaryDirectory() { std::filesystem::remove_all(path_); }

    const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_;
};

void write_bmp(const std::filesystem::path& path, std::uint8_t red, std::uint8_t green, std::uint8_t blue) {
    constexpr std::int32_t width       = 2;
    constexpr std::int32_t height      = 2;
    constexpr std::uint32_t row_stride = 8;
    constexpr std::uint32_t image_size = row_stride * height;

    std::ofstream output(path, std::ios::binary);
    auto write_u16 = [&](std::uint16_t value) {
        const char bytes[2]{ static_cast<char>(value & 0xff), static_cast<char>((value >> 8) & 0xff) };
        output.write(bytes, 2);
    };
    auto write_u32 = [&](std::uint32_t value) {
        const char bytes[4]{ static_cast<char>(value & 0xff), static_cast<char>((value >> 8) & 0xff),
                             static_cast<char>((value >> 16) & 0xff), static_cast<char>((value >> 24) & 0xff) };
        output.write(bytes, 4);
    };

    output.write("BM", 2);
    write_u32(14 + 40 + image_size);
    write_u16(0);
    write_u16(0);
    write_u32(54);
    write_u32(40);
    write_u32(static_cast<std::uint32_t>(width));
    write_u32(static_cast<std::uint32_t>(height));
    write_u16(1);
    write_u16(24);
    write_u32(0);
    write_u32(image_size);
    write_u32(2835);
    write_u32(2835);
    write_u32(0);
    write_u32(0);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            output.put(static_cast<char>(blue));
            output.put(static_cast<char>(green));
            output.put(static_cast<char>(red));
        }
        output.put('\0');
        output.put('\0');
    }
}

TEST(ObjAssetImporter, ReimportKeepsIdAndAssetLibraryLoadsCookedMesh) {
    TemporaryDirectory directory;
    const auto assets  = directory.path() / "Assets";
    const auto library = directory.path() / ".vulcal_engine";
    std::filesystem::create_directories(assets);
    const auto source = assets / "triangle.obj";
    {
        std::ofstream output(source);
        output << "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n";
    }

    const auto first_id  = apps::asset_import::ObjAssetImporter::import(source, directory.path(), library);
    const auto second_id = apps::asset_import::ObjAssetImporter::import(source, directory.path(), library);
    ASSERT_EQ(first_id, second_id);
    EXPECT_TRUE(std::filesystem::exists(source.string() + ".meta"));
    const auto metadata = apps::asset_import::read_metadata(apps::asset_import::metadata_path(source));
    EXPECT_EQ(metadata.id.value(), first_id.value());
    EXPECT_EQ(metadata.format_version, apps::asset_import::metadata_format_version);

    const auto mesh = vulcal::asset::AssetLibrary{ library }.load_mesh(first_id);
    ASSERT_EQ(mesh.vertices_.size(), 3u);
    ASSERT_EQ(mesh.indices_.size(), 3u);
    EXPECT_FLOAT_EQ(mesh.vertices_[1].position.x, 1.0f);
    EXPECT_FLOAT_EQ(mesh.vertices_[2].position.y, 1.0f);
    EXPECT_EQ(metadata.type, vulcal::asset::AssetType::Mesh);
}

TEST(AssetImporter, DispatchesObjAndVmatSourcesByExtension) {
    TemporaryDirectory directory;
    const auto assets  = directory.path() / "Assets";
    const auto library = directory.path() / ".vulcal_engine";
    std::filesystem::create_directories(assets);

    const auto mesh_source = assets / "triangle.OBJ";
    {
        std::ofstream output(mesh_source);
        output << "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n";
    }

    const auto material_source = assets / "material.vmat";
    {
        std::ofstream output(material_source);
        output << "format_version: 1\nbase_color_factor: [0.2, 0.3, 0.4]\nmetallic_factor: 0.0\nroughness_factor: 0.5\n";
    }

    const auto mesh_result     = apps::asset_import::AssetImporter::import(mesh_source, directory.path(), library);
    const auto material_result = apps::asset_import::AssetImporter::import(material_source, directory.path(), library);
    ASSERT_TRUE(std::holds_alternative<vulcal::asset::MeshAssetID>(mesh_result));
    ASSERT_TRUE(std::holds_alternative<vulcal::asset::MaterialAssetID>(material_result));
    const auto mesh_id     = std::get<vulcal::asset::MeshAssetID>(mesh_result);
    const auto material_id = std::get<vulcal::asset::MaterialAssetID>(material_result);

    EXPECT_TRUE(std::filesystem::exists(library / (mesh_id.to_string() + ".vmesh")));
    EXPECT_TRUE(std::filesystem::exists(library / (material_id.to_string() + ".vmatc")));
    EXPECT_EQ(apps::asset_import::read_metadata(apps::asset_import::metadata_path(mesh_source)).type, vulcal::asset::AssetType::Mesh);
    EXPECT_EQ(apps::asset_import::read_metadata(apps::asset_import::metadata_path(material_source)).type,
              vulcal::asset::AssetType::Material);
}

TEST(AssetImporter, DispatchesTextureSourcesByExtension) {
    TemporaryDirectory directory;
    const auto assets  = directory.path() / "Assets";
    const auto library = directory.path() / ".vulcal_engine";
    std::filesystem::create_directories(assets);

    const auto source = assets / "sprite.BMP";
    write_bmp(source, 10, 20, 30);

    const auto result = apps::asset_import::AssetImporter::import(source, directory.path(), library);
    ASSERT_TRUE(std::holds_alternative<vulcal::asset::TextureAssetID>(result));
    const auto id = std::get<vulcal::asset::TextureAssetID>(result);

    EXPECT_TRUE(std::filesystem::exists(library / (id.to_string() + ".vtex")));
    EXPECT_EQ(apps::asset_import::read_metadata(apps::asset_import::metadata_path(source)).type, vulcal::asset::AssetType::Texture);
}

TEST(AssetImporter, ImportsSourcesOutsideAssetsButInsideProject) {
    TemporaryDirectory directory;
    const auto library = directory.path() / ".vulcal_engine";
    const auto source  = directory.path() / "Meshes" / "triangle.obj";
    std::filesystem::create_directories(source.parent_path());
    {
        std::ofstream output(source);
        output << "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n";
    }

    const auto result = apps::asset_import::AssetImporter::import(source, directory.path(), library);
    ASSERT_TRUE(std::holds_alternative<vulcal::asset::MeshAssetID>(result));
    const auto id = std::get<vulcal::asset::MeshAssetID>(result);

    EXPECT_TRUE(std::filesystem::exists(library / (id.to_string() + ".vmesh")));
    EXPECT_TRUE(std::filesystem::exists(apps::asset_import::metadata_path(source)));
}

TEST(TextureAssetImporter, ReimportKeepsIdAndAssetLibraryLoadsCookedTexture) {
    TemporaryDirectory directory;
    const auto assets  = directory.path() / "Assets";
    const auto library = directory.path() / ".vulcal_engine";
    std::filesystem::create_directories(assets);
    const auto source = assets / "sprite.bmp";
    write_bmp(source, 10, 20, 30);

    const auto first_id = apps::asset_import::TextureAssetImporter::import(source, directory.path(), library);
    write_bmp(source, 40, 50, 60);
    const auto second_id = apps::asset_import::TextureAssetImporter::import(source, directory.path(), library);
    ASSERT_EQ(first_id, second_id);

    const auto metadata = apps::asset_import::read_metadata(apps::asset_import::metadata_path(source));
    EXPECT_EQ(metadata.id.value(), first_id.value());
    EXPECT_EQ(metadata.type, vulcal::asset::AssetType::Texture);
    EXPECT_TRUE(std::filesystem::exists(library / (first_id.to_string() + ".vtex")));

    const auto texture = vulcal::asset::AssetLibrary{ library }.load_texture(first_id);
    EXPECT_EQ(texture.width_, 2u);
    EXPECT_EQ(texture.height_, 2u);
    EXPECT_EQ(texture.format_, vulchovy::render::TextureFormat::RGBA8_SRGB);
    ASSERT_EQ(texture.pixels_.size(), 16u);
    EXPECT_EQ(texture.pixels_[0], 40u);
    EXPECT_EQ(texture.pixels_[1], 50u);
    EXPECT_EQ(texture.pixels_[2], 60u);
    EXPECT_EQ(texture.pixels_[3], 255u);
}

TEST(TextureAssetImporter, RejectsSupportedImageDataWithUnsupportedExtension) {
    TemporaryDirectory directory;
    const auto library = directory.path() / ".vulcal_engine";
    const auto source  = directory.path() / "sprite.txt";
    write_bmp(source, 10, 20, 30);

    EXPECT_THROW(apps::asset_import::TextureAssetImporter::import(source, directory.path(), library), std::invalid_argument);
    EXPECT_FALSE(std::filesystem::exists(apps::asset_import::metadata_path(source)));
    EXPECT_FALSE(std::filesystem::exists(library));
}

TEST(AssetImporter, RejectsSourcesOutsideProjectAndUnsupportedExtensions) {
    TemporaryDirectory directory;
    const auto library           = directory.path() / ".vulcal_engine";
    const auto outside_directory = directory.path().parent_path() / (directory.path().filename().string() + "_outside");
    std::filesystem::create_directories(outside_directory);

    const auto outside_source = outside_directory / "outside.obj";
    {
        std::ofstream output(outside_source);
        output << "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n";
    }
    const auto unsupported_source = directory.path() / "notes.txt";
    {
        std::ofstream output(unsupported_source);
        output << "not an importable asset\n";
    }

    EXPECT_THROW(apps::asset_import::AssetImporter::import(outside_source, directory.path(), library), std::invalid_argument);
    EXPECT_THROW(apps::asset_import::AssetImporter::import(unsupported_source, directory.path(), library), std::invalid_argument);

    std::filesystem::remove_all(outside_directory);
}

TEST(MaterialAssetImporter, ReimportKeepsIdAndAssetLibraryLoadsCookedMaterial) {
    TemporaryDirectory directory;
    const auto assets  = directory.path() / "Assets";
    const auto library = directory.path() / ".vulcal_engine";
    std::filesystem::create_directories(assets);
    const auto source = assets / "Materials" / "test.vmat";
    std::filesystem::create_directories(source.parent_path());

    auto write_source = [&](float diffuse, float shininess) {
        std::ofstream output(source);
        output << "format_version: 1\n"
                  "base_color_factor: ["
               << diffuse
               << ", 0.3, 0.4]\n"
                  "metallic_factor: 0.75\n"
                  "roughness_factor: "
               << shininess << "\n";
    };

    write_source(0.2f, 0.8f);
    const auto first_id = apps::asset_import::MaterialAssetImporter::import(source, directory.path(), library);
    write_source(0.7f, 0.25f);
    const auto second_id = apps::asset_import::MaterialAssetImporter::import(source, directory.path(), library);
    ASSERT_EQ(first_id, second_id);

    const auto metadata = apps::asset_import::read_metadata(apps::asset_import::metadata_path(source));
    EXPECT_EQ(metadata.id.value(), first_id.value());
    EXPECT_EQ(metadata.type, vulcal::asset::AssetType::Material);
    EXPECT_TRUE(std::filesystem::exists(library / (first_id.to_string() + ".vmatc")));

    const auto material = vulcal::asset::AssetLibrary{ library }.load_material(first_id);
    EXPECT_FLOAT_EQ(material.base_color_factor_.x, 0.7f);
    EXPECT_FLOAT_EQ(material.base_color_factor_.y, 0.3f);
    EXPECT_FLOAT_EQ(material.base_color_factor_.z, 0.4f);
    EXPECT_FLOAT_EQ(material.base_color_factor_.w, 1.0f);
    EXPECT_FLOAT_EQ(material.metallic_factor_, 0.75f);
    EXPECT_FLOAT_EQ(material.roughness_factor_, 0.25f);
}

TEST(MaterialAssetImporter, RejectsSourceWhoseMetadataDeclaresAnotherType) {
    TemporaryDirectory directory;
    const auto assets  = directory.path() / "Assets";
    const auto library = directory.path() / ".vulcal_engine";
    std::filesystem::create_directories(assets);
    const auto source = assets / "mismatch.vmat";
    {
        std::ofstream output(source);
        output << "format_version: 1\nbase_color_factor: [0.9, 0.9, 0.9]\nmetallic_factor: 0.0\nroughness_factor: 0.5\n";
    }
    apps::asset_import::write_metadata(apps::asset_import::metadata_path(source),
                                       { .id = base::UUID{ 99 }, .type = vulcal::asset::AssetType::Mesh });

    EXPECT_THROW(apps::asset_import::MaterialAssetImporter::import(source, directory.path(), library), std::invalid_argument);
    EXPECT_FALSE(std::filesystem::exists(library / "99.vmatc"));
}

TEST(AssetMetadata, RejectsLegacyMetadataWithoutType) {
    TemporaryDirectory directory;
    const auto path = directory.path() / "legacy.obj.meta";
    {
        std::ofstream output(path);
        output << "format_version: 1\nid: 7\n";
    }

    EXPECT_THROW(apps::asset_import::read_metadata(path), std::runtime_error);
}

TEST(AssetMetadata, RejectsUnsupportedFormatVersion) {
    TemporaryDirectory directory;
    const auto path = directory.path() / "future.obj.meta";
    {
        std::ofstream output(path);
        output << "format_version: 2\nid: 7\ntype: mesh\n";
    }

    EXPECT_THROW(apps::asset_import::read_metadata(path), std::runtime_error);
}

TEST(AssetLibrary, RejectsCorruptCookedMesh) {
    TemporaryDirectory directory;
    const vulcal::asset::MeshAssetID id{ 1311768467463790320ull };
    const auto path = directory.path() / (id.to_string() + ".vmesh");
    {
        std::ofstream output(path, std::ios::binary);
        output << "invalid";
    }

    EXPECT_THROW(vulcal::asset::AssetLibrary{ directory.path() }.load_mesh(id), std::runtime_error);
}

TEST(GltfAssetImporter, ImportsGltfWithHierarchyMaterialAndReimportKeepsSubAssetIds) {
    TemporaryDirectory directory;
    const auto assets  = directory.path() / "Assets" / "Models";
    const auto library = directory.path() / ".vulcal_engine";
    std::filesystem::create_directories(assets);

    // 3 vertices (vec3 = 36 bytes) + 3 uint16 indices (6 bytes, padded to 8 bytes) = 44 bytes.
    const auto bin_path = assets / "tri.bin";
    {
        std::ofstream bin(bin_path, std::ios::binary);
        for (float f: { 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f }) {
            base::binary::write_float_le(bin, f);
        }
        const std::uint16_t indices[4]{ 0, 1, 2, 0 };
        bin.write(reinterpret_cast<const char*>(indices), sizeof(indices));
    }

    const auto gltf_path = assets / "triangle.gltf";
    {
        std::ofstream gltf(gltf_path);
        gltf << R"({
  "asset": { "version": "2.0" },
  "scene": 0,
  "scenes": [{ "nodes": [0] }],
  "nodes": [
    { "name": "Rig", "translation": [2.0, 3.0, 4.0], "children": [1] },
    { "name": "Blade", "mesh": 0, "translation": [0.0, 1.0, 0.0] }
  ],
  "materials": [{
    "name": "Steel",
    "pbrMetallicRoughness": {
      "baseColorFactor": [0.8, 0.2, 0.1, 0.9],
      "metallicFactor": 0.9,
      "roughnessFactor": 0.25
    },
    "alphaMode": "MASK",
    "alphaCutoff": 0.4,
    "doubleSided": true
  }],
  "meshes": [{
    "name": "TriMesh",
    "primitives": [{
      "attributes": { "POSITION": 0 },
      "indices": 1,
      "material": 0
    }]
  }],
  "buffers": [{ "uri": "tri.bin", "byteLength": 44 }],
  "bufferViews": [
    { "buffer": 0, "byteOffset": 0, "byteLength": 36 },
    { "buffer": 0, "byteOffset": 36, "byteLength": 6 }
  ],
  "accessors": [
    { "bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3", "min": [0,0,0], "max": [1,1,0] },
    { "bufferView": 1, "componentType": 5123, "count": 3, "type": "SCALAR" }
  ]
})";
    }

    const auto imported = apps::asset_import::AssetImporter::import(gltf_path, directory.path(), library);
    ASSERT_TRUE(std::holds_alternative<vulcal::asset::PrefabAssetID>(imported));
    const auto first_id   = std::get<vulcal::asset::PrefabAssetID>(imported);
    const auto first_meta = apps::asset_import::read_metadata(apps::asset_import::metadata_path(gltf_path));
    ASSERT_EQ(first_meta.type, vulcal::asset::AssetType::Prefab);
    ASSERT_TRUE(first_meta.sub_assets.contains("mesh:0"));
    ASSERT_TRUE(first_meta.sub_assets.contains("material:0"));

    // Reimport keeps main prefab ID and all sub-asset IDs stable.
    const auto second_id   = apps::asset_import::GltfAssetImporter::import(gltf_path, directory.path(), library);
    const auto second_meta = apps::asset_import::read_metadata(apps::asset_import::metadata_path(gltf_path));
    EXPECT_EQ(second_id, first_id);
    EXPECT_EQ(second_meta.sub_assets.at("mesh:0").id, first_meta.sub_assets.at("mesh:0").id);
    EXPECT_EQ(second_meta.sub_assets.at("material:0").id, first_meta.sub_assets.at("material:0").id);

    const vulcal::asset::AssetLibrary lib{ library };
    const auto prefab = lib.load_prefab(first_id);
    vulcal::scene::Scene scene;
    const auto roots = scene.instantiate_prefab(prefab);
    ASSERT_EQ(roots.size(), 1u);
    EXPECT_EQ(roots[0].get_component<vulcal::scene::TagComponent>().name_, "Rig");
    EXPECT_EQ(roots[0].get_component<vulcal::scene::TransformComponent>().translation_, (glm::vec3{ 2.0f, 3.0f, 4.0f }));
    ASSERT_EQ(roots[0].children().size(), 1u);

    const auto child = roots[0].children()[0];
    EXPECT_EQ(child.get_component<vulcal::scene::TagComponent>().name_, "Blade");
    ASSERT_TRUE(child.has_component<vulcal::scene::MeshRendererComponent>());
    const auto& mr = child.get_component<vulcal::scene::MeshRendererComponent>();
    EXPECT_EQ(mr.mesh_asset_id_.value(), first_meta.sub_assets.at("mesh:0").id.value());
    EXPECT_EQ(mr.material_asset_id_.value(), first_meta.sub_assets.at("material:0").id.value());

    const auto mesh = lib.load_mesh(mr.mesh_asset_id_);
    EXPECT_EQ(mesh.vertices_.size(), 3u);
    EXPECT_EQ(mesh.indices_.size(), 3u);
    ASSERT_EQ(mesh.submeshes_.size(), 1u);
    // Missing normals were auto-generated along +Z.
    EXPECT_NEAR(mesh.vertices_[0].normal.z, 1.0f, 1e-4f);

    const auto mat = lib.load_material(mr.material_asset_id_);
    EXPECT_FLOAT_EQ(mat.metallic_factor_, 0.9f);
    EXPECT_FLOAT_EQ(mat.roughness_factor_, 0.25f);
    EXPECT_EQ(mat.alpha_mode_, vulchovy::render::AlphaMode::Mask);
    EXPECT_FLOAT_EQ(mat.alpha_cutoff_, 0.4f);
    EXPECT_TRUE(mat.double_sided_);
}

TEST(GltfAssetImporter, ImportsBinaryGlbContainer) {
    TemporaryDirectory directory;
    const auto assets  = directory.path() / "Assets";
    const auto library = directory.path() / ".vulcal_engine";
    std::filesystem::create_directories(assets);

    std::string json = R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"name":"GlbTri","mesh":0}],"meshes":[{"primitives":[{"attributes":{"POSITION":0}}]}],"buffers":[{"byteLength":36}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36}],"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[0,0,0],"max":[1,1,0]}]})";
    while (json.size() % 4 != 0) json.push_back(' ');

    const std::uint32_t json_len   = static_cast<std::uint32_t>(json.size());
    const std::uint32_t bin_len    = 36u;
    const std::uint32_t total_len  = 12u + 8u + json_len + 8u + bin_len;

    const auto glb_path = assets / "minimal.glb";
    {
        std::ofstream glb(glb_path, std::ios::binary);
        base::binary::write_u32_le(glb, 0x46546C67u); // "glTF"
        base::binary::write_u32_le(glb, 2u);          // version 2
        base::binary::write_u32_le(glb, total_len);
        base::binary::write_u32_le(glb, json_len);
        base::binary::write_u32_le(glb, 0x4E4F534Au); // "JSON"
        glb.write(json.data(), static_cast<std::streamsize>(json.size()));
        base::binary::write_u32_le(glb, bin_len);
        base::binary::write_u32_le(glb, 0x004E4942u); // "BIN\0"
        for (float f: { 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f }) {
            base::binary::write_float_le(glb, f);
        }
    }

    const auto prefab_id = apps::asset_import::GltfAssetImporter::import(glb_path, directory.path(), library);
    const vulcal::asset::AssetLibrary lib{ library };
    vulcal::scene::Scene scene;
    const auto roots = scene.instantiate_prefab(lib.load_prefab(prefab_id));
    ASSERT_EQ(roots.size(), 1u);
    EXPECT_EQ(roots[0].get_component<vulcal::scene::TagComponent>().name_, "GlbTri");
    ASSERT_TRUE(roots[0].has_component<vulcal::scene::MeshRendererComponent>());
    const auto mesh = lib.load_mesh(roots[0].get_component<vulcal::scene::MeshRendererComponent>().mesh_asset_id_);
    EXPECT_EQ(mesh.vertices_.size(), 3u);
    EXPECT_EQ(mesh.indices_.size(), 3u);
}

TEST(FbxAssetImporter, ImportsAsciiFbxWithHierarchyQuadTriangulationMaterialAndReimport) {
    TemporaryDirectory directory;
    const auto assets  = directory.path() / "Assets" / "Models";
    const auto library = directory.path() / ".vulcal_engine";
    std::filesystem::create_directories(assets);

    const auto fbx_path = assets / "quad_rig.fbx";
    {
        std::ofstream fbx(fbx_path);
        fbx << R"(; FBX 7.4.0 project file
FBXHeaderExtension:  {
    FBXHeaderVersion: 1003
    FBXVersion: 7400
}
GlobalSettings:  {
    Version: 1000
    Properties70:  {
        P: "UnitScaleFactor", "double", "Number", "", 100
        P: "UpAxis", "int", "Integer", "", 1
        P: "UpAxisSign", "int", "Integer", "", 1
        P: "FrontAxis", "int", "Integer", "", 2
        P: "FrontAxisSign", "int", "Integer", "", 1
        P: "CoordAxis", "int", "Integer", "", 0
        P: "CoordAxisSign", "int", "Integer", "", 1
    }
}
Objects:  {
    Geometry: 1001, "Geometry::QuadMesh", "Mesh" {
        Vertices: *12 {
            a: 0,0,0, 1,0,0, 1,1,0, 0,1,0
        }
        PolygonVertexIndex: *4 {
            a: 0,1,2,-4
        }
        LayerElementUV: 0 {
            Version: 101
            MappingInformationType: "ByPolygonVertex"
            ReferenceInformationType: "Direct"
            UV: *8 {
                a: 0,0, 1,0, 1,1, 0,1
            }
        }
        Layer: 0 {
            Version: 100
            LayerElement:  {
                Type: "LayerElementUV"
                TypedIndex: 0
            }
        }
    }
    Material: 2001, "Material::Copper", "" {
        Version: 102
        ShadingModel: "phong"
        Properties70:  {
            P: "DiffuseColor", "Color", "", "A", 0.8, 0.4, 0.2
            P: "DiffuseFactor", "Number", "", "A", 1.0
            P: "TransparentColor", "Color", "", "A", 0.0, 0.0, 0.0
            P: "TransparencyFactor", "Number", "", "A", 1.0
        }
    }
    Model: 3001, "Model::Rig", "Null" {
        Version: 232
        Properties70:  {
            P: "Lcl Translation", "Lcl Translation", "", "A", 2, 3, 4
        }
    }
    Model: 3002, "Model::Panel", "Mesh" {
        Version: 232
        Properties70:  {
            P: "Lcl Translation", "Lcl Translation", "", "A", 0, 1, 0
        }
    }
}
Connections:  {
    C: "OO", 3001, 0
    C: "OO", 3002, 3001
    C: "OO", 1001, 3002
    C: "OO", 2001, 3002
}
)";
    }

    const auto imported = apps::asset_import::AssetImporter::import(fbx_path, directory.path(), library);
    ASSERT_TRUE(std::holds_alternative<vulcal::asset::PrefabAssetID>(imported));
    const auto first_id   = std::get<vulcal::asset::PrefabAssetID>(imported);
    const auto first_meta = apps::asset_import::read_metadata(apps::asset_import::metadata_path(fbx_path));
    ASSERT_EQ(first_meta.type, vulcal::asset::AssetType::Prefab);
    ASSERT_TRUE(first_meta.sub_assets.contains("mesh_0"));
    ASSERT_TRUE(first_meta.sub_assets.contains("mat_0"));

    // Reimport keeps main prefab ID and sub-asset IDs stable.
    const auto second_id   = apps::asset_import::FbxAssetImporter::import(fbx_path, directory.path(), library);
    const auto second_meta = apps::asset_import::read_metadata(apps::asset_import::metadata_path(fbx_path));
    EXPECT_EQ(second_id, first_id);
    EXPECT_EQ(second_meta.sub_assets.at("mesh_0").id, first_meta.sub_assets.at("mesh_0").id);
    EXPECT_EQ(second_meta.sub_assets.at("mat_0").id, first_meta.sub_assets.at("mat_0").id);

    const vulcal::asset::AssetLibrary lib{ library };
    vulcal::scene::Scene scene;
    const auto roots = scene.instantiate_prefab(lib.load_prefab(first_id));
    ASSERT_EQ(roots.size(), 1u);
    EXPECT_EQ(roots[0].get_component<vulcal::scene::TagComponent>().name_, "Rig");
    const auto& rig_pos = roots[0].get_component<vulcal::scene::TransformComponent>().translation_;
    EXPECT_NEAR(rig_pos.x, 2.0f, 1e-4f);
    EXPECT_NEAR(rig_pos.y, 3.0f, 1e-4f);
    EXPECT_NEAR(rig_pos.z, 4.0f, 1e-4f);
    ASSERT_EQ(roots[0].children().size(), 1u);

    const auto child = roots[0].children()[0];
    EXPECT_EQ(child.get_component<vulcal::scene::TagComponent>().name_, "Panel");
    ASSERT_TRUE(child.has_component<vulcal::scene::MeshRendererComponent>());
    const auto& mr = child.get_component<vulcal::scene::MeshRendererComponent>();
    EXPECT_EQ(mr.mesh_asset_id_.value(), first_meta.sub_assets.at("mesh_0").id.value());
    EXPECT_EQ(mr.material_asset_id_.value(), first_meta.sub_assets.at("mat_0").id.value());

    const auto mesh = lib.load_mesh(mr.mesh_asset_id_);
    EXPECT_EQ(mesh.indices_.size(), 6u); // 1 quad -> 2 triangles
    ASSERT_EQ(mesh.submeshes_.size(), 1u);
    EXPECT_NEAR(mesh.bounds_min_.x, 0.0f, 1e-4f);
    EXPECT_NEAR(mesh.bounds_max_.x, 1.0f, 1e-4f);
    EXPECT_NEAR(mesh.bounds_max_.y, 1.0f, 1e-4f);

    const auto mat = lib.load_material(mr.material_asset_id_);
    EXPECT_NEAR(mat.base_color_factor_.r, 0.8f, 1e-4f);
    EXPECT_NEAR(mat.base_color_factor_.g, 0.4f, 1e-4f);
    EXPECT_NEAR(mat.base_color_factor_.b, 0.2f, 1e-4f);
    EXPECT_NEAR(mat.base_color_factor_.a, 1.0f, 1e-4f);
    EXPECT_EQ(mat.alpha_mode_, vulchovy::render::AlphaMode::Opaque);
}

TEST(TextureAssetImporter, ImportsLegacyDxt1AndDx10Bc7DdsWithMipChains) {
    TemporaryDirectory directory;
    const auto assets  = directory.path() / "Assets" / "Textures";
    const auto library = directory.path() / ".vulcal_engine";
    std::filesystem::create_directories(assets);

    auto write_dds = [](const std::filesystem::path& path, std::uint32_t w, std::uint32_t h,
                        std::uint32_t mips, std::uint32_t fourcc, std::uint32_t dxgi_format,
                        const std::vector<std::uint8_t>& payload) {
        std::ofstream out(path, std::ios::binary);
        base::binary::write_u32_le(out, 0x20534444u); // "DDS "
        std::array<std::uint32_t, 31> hdr{};
        hdr[0]  = 124u;                                      // dwSize
        hdr[1]  = 0x00001007u | (mips > 1 ? 0x00020000u : 0u); // flags + MIPMAPCOUNT
        hdr[2]  = h;                                         // dwHeight
        hdr[3]  = w;                                         // dwWidth
        hdr[6]  = mips;                                      // dwMipMapCount
        hdr[18] = 32u;                                       // ddspf.dwSize
        hdr[19] = 0x4u;                                      // DDPF_FOURCC
        hdr[20] = fourcc;                                    // dwFourCC
        for (const auto v : hdr) base::binary::write_u32_le(out, v);
        if (dxgi_format != 0) {
            base::binary::write_u32_le(out, dxgi_format);
            base::binary::write_u32_le(out, 3u); // TEXTURE2D
            base::binary::write_u32_le(out, 0u); // miscFlag
            base::binary::write_u32_le(out, 1u); // arraySize
            base::binary::write_u32_le(out, 0u); // miscFlags2
        }
        out.write(reinterpret_cast<const char*>(payload.data()), static_cast<std::streamsize>(payload.size()));
    };

    // 1. Legacy DXT1 8x8 with 3 mips: 32 + 8 + 8 = 48 bytes.
    const auto dxt1_path = assets / "albedo_dxt1.dds";
    write_dds(dxt1_path, 8, 8, 3, 0x31545844u /* "DXT1" */, 0u, std::vector<std::uint8_t>(48u, 0x55u));
    const auto dxt1_imported = apps::asset_import::AssetImporter::import(dxt1_path, directory.path(), library);
    ASSERT_TRUE(std::holds_alternative<vulcal::asset::TextureAssetID>(dxt1_imported));
    const vulcal::asset::AssetLibrary lib{ library };
    const auto dxt1_tex = lib.load_texture(std::get<vulcal::asset::TextureAssetID>(dxt1_imported));
    EXPECT_EQ(dxt1_tex.width_, 8u);
    EXPECT_EQ(dxt1_tex.height_, 8u);
    EXPECT_EQ(dxt1_tex.mip_levels_, 3u);
    EXPECT_EQ(dxt1_tex.format_, vulchovy::render::TextureFormat::BC1_RGBA_SRGB);
    EXPECT_FALSE(dxt1_tex.generate_mipmaps_);
    EXPECT_EQ(dxt1_tex.pixels_.size(), 48u);

    // 2. DX10 BC5_UNORM 4x4 with 1 mip: 16 bytes.
    const auto bc5_path = assets / "normal_bc5.dds";
    write_dds(bc5_path, 4, 4, 1, 0x30315844u /* "DX10" */, 83u /* DXGI_FORMAT_BC5_UNORM */,
              std::vector<std::uint8_t>(16u, 0x80u));
    const auto bc5_imported = apps::asset_import::AssetImporter::import(bc5_path, directory.path(), library);
    ASSERT_TRUE(std::holds_alternative<vulcal::asset::TextureAssetID>(bc5_imported));
    const auto bc5_tex = lib.load_texture(std::get<vulcal::asset::TextureAssetID>(bc5_imported));
    EXPECT_EQ(bc5_tex.format_, vulchovy::render::TextureFormat::BC5_RG_UNORM);
    EXPECT_EQ(bc5_tex.mip_levels_, 1u);
    EXPECT_EQ(bc5_tex.pixels_.size(), 16u);
}

TEST(AudioAssetImporter, ImportsWavAndReimportKeepsId) {
    TemporaryDirectory directory;
    const auto assets  = directory.path() / "Assets" / "Audio";
    const auto library = directory.path() / ".vulcal_engine";
    std::filesystem::create_directories(assets);

    const auto wav_path = assets / "click.wav";
    {
        std::ofstream out(wav_path, std::ios::binary);
        const char header[44] = {
            'R','I','F','F', 40,0,0,0, 'W','A','V','E',
            'f','m','t',' ', 16,0,0,0, 1,0, 1,0, 68,(char)0xAC,0,0, (char)0x88,0x58,1,0, 2,0, 16,0,
            'd','a','t','a', 4,0,0,0
        };
        out.write(header, 44);
        const std::int16_t samples[2]{ 0, 1000 };
        out.write(reinterpret_cast<const char*>(samples), sizeof(samples));
    }

    const auto imported = apps::asset_import::AssetImporter::import(wav_path, directory.path(), library);
    ASSERT_TRUE(std::holds_alternative<vulcal::asset::AudioAssetID>(imported));
    const auto first_id = std::get<vulcal::asset::AudioAssetID>(imported);

    const auto reimported = apps::asset_import::AudioAssetImporter::import(wav_path, directory.path(), library);
    EXPECT_EQ(reimported, first_id);

    const vulcal::asset::AssetLibrary lib{ library };
    const auto audio = lib.load_audio(first_id);
    EXPECT_EQ(audio.format_, vulcal::asset::AudioFormat::Wav);
    EXPECT_FALSE(audio.stream_);
    EXPECT_EQ(audio.encoded_bytes_.size(), 48u);
}

} // namespace
