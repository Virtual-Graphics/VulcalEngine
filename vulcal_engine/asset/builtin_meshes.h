#pragma once

#include "asset/asset_id.h"
#include "render/resources/mesh_data.h"

#include <array>
#include <optional>
#include <string_view>

namespace vulcal::asset {

enum class BuiltinMeshType {
    Cube,
    Sphere,
    Plane,
    Cylinder,
    Capsule,
};

constexpr std::array<BuiltinMeshType, 5> kBuiltinMeshTypes{
    BuiltinMeshType::Cube,
    BuiltinMeshType::Sphere,
    BuiltinMeshType::Plane,
    BuiltinMeshType::Cylinder,
    BuiltinMeshType::Capsule,
};

MeshAssetID builtin_mesh_id(BuiltinMeshType type);
std::optional<BuiltinMeshType> find_builtin_mesh_type(MeshAssetID id);
std::string_view builtin_mesh_name(BuiltinMeshType type);
vulchovy::render::MeshData generate_builtin_mesh(BuiltinMeshType type);

} // namespace vulcal::asset
