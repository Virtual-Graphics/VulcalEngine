#pragma once
#include "base/logger.h"
#include "render/resources/mesh_data.h"
#include "tiny_obj_loader.h"
#include <filesystem>
#include <string>
namespace apps::asset_import {

class OBJImporter {
public:
    static vulchovy::render::MeshData load_obj(const std::filesystem::path& path) {
        tinyobj::attrib_t attrib;
        std::vector<tinyobj::shape_t> shapes;
        std::vector<tinyobj::material_t> materials;
        std::string warn, err;

        bool success = tinyobj::LoadObj(&attrib, &shapes, &materials, &warn, &err, path.string().c_str());

        if (!warn.empty()) {
            base::log::warn("[asset][obj] {}: {}", path.string(), warn);
        }

        if (!err.empty()) {
            base::log::error("[asset][obj] {}: {}", path.string(), err);
        }

        if (!success) {
            return {};
        }

        bool has_normals = !attrib.normals.empty();
        if (!has_normals) {
            base::log::warn("[asset][obj] {} has no normals; generating face normals", path.string());
        }

        vulchovy::render::MeshData mesh;
        std::uint32_t next = 0;
        const bool has_uvs = !attrib.texcoords.empty();
        bool has_bounds    = false;

        auto push_vertex = [&](glm::vec3 pos, glm::vec3 normal, glm::vec2 uv) {
            if (!has_bounds) {
                mesh.bounds_min_ = pos;
                mesh.bounds_max_ = pos;
                has_bounds       = true;
            } else {
                mesh.bounds_min_ = glm::min(mesh.bounds_min_, pos);
                mesh.bounds_max_ = glm::max(mesh.bounds_max_, pos);
            }
            mesh.vertices_.push_back({ pos, normal, uv, glm::vec4{ 1.0f, 0.0f, 0.0f, 1.0f } });
            mesh.indices_.push_back(next++);
        };

        auto read_uv = [&](const tinyobj::index_t& idx) -> glm::vec2 {
            if (!has_uvs || idx.texcoord_index < 0) return glm::vec2{ 0.0f };
            const std::size_t base = static_cast<std::size_t>(2 * idx.texcoord_index);
            if (base + 1 >= attrib.texcoords.size()) return glm::vec2{ 0.0f };
            return glm::vec2{ attrib.texcoords[base], attrib.texcoords[base + 1] };
        };

        for (const auto& shape: shapes) {
            const auto& idx = shape.mesh.indices;
            if (has_normals) {
                for (const auto& i: idx) {
                    float vx = attrib.vertices[3 * i.vertex_index + 0];
                    float vy = attrib.vertices[3 * i.vertex_index + 1];
                    float vz = attrib.vertices[3 * i.vertex_index + 2];

                    float nx = attrib.normals[3 * i.normal_index + 0];
                    float ny = attrib.normals[3 * i.normal_index + 1];
                    float nz = attrib.normals[3 * i.normal_index + 2];

                    push_vertex(glm::vec3{ vx, vy, vz }, glm::vec3{ nx, ny, nz }, read_uv(i));
                }
            } else {
                for (std::size_t i = 0; i + 2 < idx.size(); i += 3) {
                    auto p = [&](std::size_t k) {
                        int vi = idx[i + k].vertex_index;
                        return glm::vec3{ attrib.vertices[3 * vi], attrib.vertices[3 * vi + 1], attrib.vertices[3 * vi + 2] };
                    };

                    glm::vec3 p0 = p(0), p1 = p(1), p2 = p(2);
                    glm::vec3 n = glm::cross(p1 - p0, p2 - p0);
                    n           = glm::length(n) > 0.0f ? glm::normalize(n) : glm::vec3{ 0.0f, 1.0f, 0.0f };

                    push_vertex(p0, n, read_uv(idx[i + 0]));
                    push_vertex(p1, n, read_uv(idx[i + 1]));
                    push_vertex(p2, n, read_uv(idx[i + 2]));
                }
            }
        }
        if (!mesh.indices_.empty()) {
            mesh.submeshes_.push_back({ 0u, static_cast<std::uint32_t>(mesh.indices_.size()), 0u });
        }
        base::log::debug("[asset][obj] parsed {} ({} shapes, {} vertices, {} indices)", path.string(), shapes.size(), mesh.vertices_.size(),
                         mesh.indices_.size());
        return mesh;
    }
};

} // namespace apps::asset_import
