#include "asset/builtin_meshes.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <glm/gtc/constants.hpp>
#include <limits>
#include <utility>

namespace vulcal::asset {
namespace {

constexpr std::uint64_t kBuiltinCubeId     = 0x5643424D00000001ULL;
constexpr std::uint64_t kBuiltinSphereId   = 0x5643424D00000002ULL;
constexpr std::uint64_t kBuiltinPlaneId    = 0x5643424D00000003ULL;
constexpr std::uint64_t kBuiltinCylinderId = 0x5643424D00000004ULL;
constexpr std::uint64_t kBuiltinCapsuleId  = 0x5643424D00000005ULL;

void finalize_mesh(vulchovy::render::MeshData& mesh) {
    if (mesh.vertices_.empty()) {
        mesh.bounds_min_ = glm::vec3{ 0.0f };
        mesh.bounds_max_ = glm::vec3{ 0.0f };
        mesh.submeshes_.clear();
        return;
    }

    glm::vec3 min_pt{ std::numeric_limits<float>::max() };
    glm::vec3 max_pt{ std::numeric_limits<float>::lowest() };
    for (const auto& v: mesh.vertices_) {
        min_pt = glm::min(min_pt, v.position);
        max_pt = glm::max(max_pt, v.position);
    }
    mesh.bounds_min_ = min_pt;
    mesh.bounds_max_ = max_pt;
    mesh.submeshes_  = {
        vulchovy::render::SubMesh{
            .index_offset_  = 0,
            .index_count_   = static_cast<std::uint32_t>(mesh.indices_.size()),
            .material_slot_ = 0,
        },
    };
}

void append_quad(vulchovy::render::MeshData& mesh, const glm::vec3& p0, const glm::vec3& p1,
                 const glm::vec3& p2, const glm::vec3& p3, const glm::vec3& normal) {
    const glm::vec3 tangent = glm::normalize(p1 - p0);
    const auto base         = static_cast<std::uint32_t>(mesh.vertices_.size());

    mesh.vertices_.push_back({ p0, normal, { 0.0f, 0.0f }, { tangent, 1.0f } });
    mesh.vertices_.push_back({ p1, normal, { 1.0f, 0.0f }, { tangent, 1.0f } });
    mesh.vertices_.push_back({ p2, normal, { 1.0f, 1.0f }, { tangent, 1.0f } });
    mesh.vertices_.push_back({ p3, normal, { 0.0f, 1.0f }, { tangent, 1.0f } });

    mesh.indices_.insert(mesh.indices_.end(), { base, base + 1, base + 2, base, base + 2, base + 3 });
}

void append_grid_indices(vulchovy::render::MeshData& mesh, std::uint32_t base, std::uint32_t rings,
                         std::uint32_t segments) {
    const std::uint32_t stride = segments + 1;
    for (std::uint32_t r = 0; r < rings; ++r) {
        for (std::uint32_t s = 0; s < segments; ++s) {
            const std::uint32_t r0 = base + r * stride + s;
            const std::uint32_t r1 = base + (r + 1) * stride + s;
            const std::uint32_t r2 = r1 + 1;
            const std::uint32_t r3 = r0 + 1;
            mesh.indices_.insert(mesh.indices_.end(), { r0, r3, r2, r0, r2, r1 });
        }
    }
}

void append_disk(vulchovy::render::MeshData& mesh, float y, float radius, const glm::vec3& normal,
                 std::uint32_t segments, bool flip_winding) {
    const glm::vec3 tangent{ 1.0f, 0.0f, 0.0f };
    const auto center_idx = static_cast<std::uint32_t>(mesh.vertices_.size());
    mesh.vertices_.push_back({ { 0.0f, y, 0.0f }, normal, { 0.5f, 0.5f }, { tangent, 1.0f } });

    const float two_pi = glm::two_pi<float>();
    for (std::uint32_t s = 0; s <= segments; ++s) {
        const float theta = two_pi * static_cast<float>(s) / static_cast<float>(segments);
        const float c     = std::cos(theta);
        const float sn    = std::sin(theta);
        mesh.vertices_.push_back({
            { radius * c, y, radius * sn },
            normal,
            { 0.5f + 0.5f * c, 0.5f + 0.5f * sn },
            { tangent, 1.0f },
        });
    }

    for (std::uint32_t s = 0; s < segments; ++s) {
        const std::uint32_t curr = center_idx + 1 + s;
        const std::uint32_t next = curr + 1;
        if (flip_winding) {
            mesh.indices_.insert(mesh.indices_.end(), { center_idx, curr, next });
        } else {
            mesh.indices_.insert(mesh.indices_.end(), { center_idx, next, curr });
        }
    }
}

vulchovy::render::MeshData make_cube() {
    vulchovy::render::MeshData mesh;
    constexpr float h = 0.5f;
    // +Z, -Z, +X, -X, +Y, -Y
    append_quad(mesh, { -h, -h,  h }, {  h, -h,  h }, {  h,  h,  h }, { -h,  h,  h }, {  0.0f,  0.0f,  1.0f });
    append_quad(mesh, {  h, -h, -h }, { -h, -h, -h }, { -h,  h, -h }, {  h,  h, -h }, {  0.0f,  0.0f, -1.0f });
    append_quad(mesh, {  h, -h,  h }, {  h, -h, -h }, {  h,  h, -h }, {  h,  h,  h }, {  1.0f,  0.0f,  0.0f });
    append_quad(mesh, { -h, -h, -h }, { -h, -h,  h }, { -h,  h,  h }, { -h,  h, -h }, { -1.0f,  0.0f,  0.0f });
    append_quad(mesh, { -h,  h,  h }, {  h,  h,  h }, {  h,  h, -h }, { -h,  h, -h }, {  0.0f,  1.0f,  0.0f });
    append_quad(mesh, { -h, -h, -h }, {  h, -h, -h }, {  h, -h,  h }, { -h, -h,  h }, {  0.0f, -1.0f,  0.0f });
    finalize_mesh(mesh);
    return mesh;
}

vulchovy::render::MeshData make_plane() {
    vulchovy::render::MeshData mesh;
    constexpr float h = 5.0f;
    append_quad(mesh, { -h, 0.0f,  h }, {  h, 0.0f,  h }, {  h, 0.0f, -h }, { -h, 0.0f, -h }, { 0.0f, 1.0f, 0.0f });
    finalize_mesh(mesh);
    return mesh;
}

vulchovy::render::MeshData make_sphere() {
    vulchovy::render::MeshData mesh;
    constexpr float radius           = 0.5f;
    constexpr std::uint32_t rings    = 16;
    constexpr std::uint32_t segments = 32;
    const float pi                   = glm::pi<float>();
    const float two_pi               = glm::two_pi<float>();

    for (std::uint32_t r = 0; r <= rings; ++r) {
        const float v     = static_cast<float>(r) / static_cast<float>(rings);
        const float phi   = pi * v;
        const float sin_p = std::sin(phi);
        const float cos_p = std::cos(phi);

        for (std::uint32_t s = 0; s <= segments; ++s) {
            const float u     = static_cast<float>(s) / static_cast<float>(segments);
            const float theta = two_pi * u;
            const float cos_t = std::cos(theta);
            const float sin_t = std::sin(theta);

            const glm::vec3 normal{ sin_p * cos_t, cos_p, sin_p * sin_t };
            const glm::vec3 tangent{ -sin_t, 0.0f, cos_t };
            mesh.vertices_.push_back({ normal * radius, normal, { u, 1.0f - v }, { tangent, 1.0f } });
        }
    }

    append_grid_indices(mesh, 0, rings, segments);
    finalize_mesh(mesh);
    return mesh;
}

vulchovy::render::MeshData make_cylinder() {
    vulchovy::render::MeshData mesh;
    constexpr float radius           = 0.5f;
    constexpr float half_height      = 1.0f;
    constexpr std::uint32_t segments = 32;
    const float two_pi               = glm::two_pi<float>();

    for (std::uint32_t r = 0; r <= 1; ++r) {
        const float y = (r == 0) ? half_height : -half_height;
        const float v = (r == 0) ? 1.0f : 0.0f;
        for (std::uint32_t s = 0; s <= segments; ++s) {
            const float u     = static_cast<float>(s) / static_cast<float>(segments);
            const float theta = two_pi * u;
            const float cos_t = std::cos(theta);
            const float sin_t = std::sin(theta);

            const glm::vec3 normal{ cos_t, 0.0f, sin_t };
            const glm::vec3 tangent{ -sin_t, 0.0f, cos_t };
            mesh.vertices_.push_back({ { radius * cos_t, y, radius * sin_t }, normal, { u, v }, { tangent, 1.0f } });
        }
    }
    append_grid_indices(mesh, 0, 1, segments);

    append_disk(mesh,  half_height, radius, { 0.0f,  1.0f, 0.0f }, segments, false);
    append_disk(mesh, -half_height, radius, { 0.0f, -1.0f, 0.0f }, segments, true);
    finalize_mesh(mesh);
    return mesh;
}

vulchovy::render::MeshData make_capsule() {
    vulchovy::render::MeshData mesh;
    constexpr float radius            = 0.5f;
    constexpr float half_cyl          = 0.5f; // total height = 2 * half_cyl + 2 * radius = 2.0
    constexpr std::uint32_t hemi_rings = 8;
    constexpr std::uint32_t segments   = 32;
    const float half_pi                = glm::half_pi<float>();
    const float two_pi                 = glm::two_pi<float>();

    const auto push_ring = [&](float y_offset, float sin_p, float cos_p, float v) {
        for (std::uint32_t s = 0; s <= segments; ++s) {
            const float u     = static_cast<float>(s) / static_cast<float>(segments);
            const float theta = two_pi * u;
            const float cos_t = std::cos(theta);
            const float sin_t = std::sin(theta);

            const glm::vec3 normal{ sin_p * cos_t, cos_p, sin_p * sin_t };
            const glm::vec3 pos = normal * radius + glm::vec3{ 0.0f, y_offset, 0.0f };
            const glm::vec3 tangent{ -sin_t, 0.0f, cos_t };
            mesh.vertices_.push_back({ pos, normal, { u, v }, { tangent, 1.0f } });
        }
    };

    const std::uint32_t total_rings = hemi_rings * 2 + 1;
    for (std::uint32_t r = 0; r <= hemi_rings; ++r) {
        const float t   = static_cast<float>(r) / static_cast<float>(hemi_rings);
        const float phi = half_pi * t;
        push_ring(half_cyl, std::sin(phi), std::cos(phi), 1.0f - 0.25f * t);
    }
    for (std::uint32_t r = 0; r <= hemi_rings; ++r) {
        const float t   = static_cast<float>(r) / static_cast<float>(hemi_rings);
        const float phi = half_pi + half_pi * t;
        push_ring(-half_cyl, std::sin(phi), std::cos(phi), 0.25f * (1.0f - t));
    }

    append_grid_indices(mesh, 0, total_rings, segments);
    finalize_mesh(mesh);
    return mesh;
}

} // namespace

MeshAssetID builtin_mesh_id(BuiltinMeshType type) {
    switch (type) {
        case BuiltinMeshType::Cube:     return MeshAssetID{ kBuiltinCubeId };
        case BuiltinMeshType::Sphere:   return MeshAssetID{ kBuiltinSphereId };
        case BuiltinMeshType::Plane:    return MeshAssetID{ kBuiltinPlaneId };
        case BuiltinMeshType::Cylinder: return MeshAssetID{ kBuiltinCylinderId };
        case BuiltinMeshType::Capsule:  return MeshAssetID{ kBuiltinCapsuleId };
    }
    std::unreachable();
}

std::optional<BuiltinMeshType> find_builtin_mesh_type(MeshAssetID id) {
    switch (id.value()) {
        case kBuiltinCubeId:     return BuiltinMeshType::Cube;
        case kBuiltinSphereId:   return BuiltinMeshType::Sphere;
        case kBuiltinPlaneId:    return BuiltinMeshType::Plane;
        case kBuiltinCylinderId: return BuiltinMeshType::Cylinder;
        case kBuiltinCapsuleId:  return BuiltinMeshType::Capsule;
        default:                 return std::nullopt;
    }
}

std::string_view builtin_mesh_name(BuiltinMeshType type) {
    switch (type) {
        case BuiltinMeshType::Cube:     return "Cube";
        case BuiltinMeshType::Sphere:   return "Sphere";
        case BuiltinMeshType::Plane:    return "Plane";
        case BuiltinMeshType::Cylinder: return "Cylinder";
        case BuiltinMeshType::Capsule:  return "Capsule";
    }
    std::unreachable();
}

vulchovy::render::MeshData generate_builtin_mesh(BuiltinMeshType type) {
    switch (type) {
        case BuiltinMeshType::Cube:     return make_cube();
        case BuiltinMeshType::Sphere:   return make_sphere();
        case BuiltinMeshType::Plane:    return make_plane();
        case BuiltinMeshType::Cylinder: return make_cylinder();
        case BuiltinMeshType::Capsule:  return make_capsule();
    }
    std::unreachable();
}

} // namespace vulcal::asset
