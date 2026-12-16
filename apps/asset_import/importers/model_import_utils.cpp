#include "asset_import/importers/model_import_utils.h"
#include "asset_import/loaders/dds_loader.h"
#include "base/string_utils.h"

#include <cmath>
#include <glm/glm.hpp>
#include <span>
#include <stb_image.h>
#include <stdexcept>
#include <string>

namespace apps::asset_import {

void generate_missing_normals(std::vector<vulchovy::render::Vertex>& vertices, std::size_t base_vertex,
                              const std::vector<std::uint32_t>& indices, std::size_t index_offset, std::size_t index_count) {
    for (std::size_t i = base_vertex; i < vertices.size(); ++i) {
        vertices[i].normal = glm::vec3{ 0.0f };
    }
    for (std::size_t i = 0; i + 2 < index_count; i += 3) {
        const auto i0 = indices[index_offset + i + 0];
        const auto i1 = indices[index_offset + i + 1];
        const auto i2 = indices[index_offset + i + 2];
        const glm::vec3 n = glm::cross(vertices[i1].position - vertices[i0].position,
                                       vertices[i2].position - vertices[i0].position);
        vertices[i0].normal += n;
        vertices[i1].normal += n;
        vertices[i2].normal += n;
    }
    for (std::size_t i = base_vertex; i < vertices.size(); ++i) {
        const float len2   = glm::dot(vertices[i].normal, vertices[i].normal);
        vertices[i].normal = len2 > 1e-12f ? glm::normalize(vertices[i].normal) : glm::vec3{ 0.0f, 1.0f, 0.0f };
    }
}

void generate_missing_tangents(std::vector<vulchovy::render::Vertex>& vertices, std::size_t base_vertex,
                               const std::vector<std::uint32_t>& indices, std::size_t index_offset, std::size_t index_count) {
    const std::size_t count = vertices.size() - base_vertex;
    std::vector<glm::vec3> tan1(count, glm::vec3{ 0.0f });
    std::vector<glm::vec3> tan2(count, glm::vec3{ 0.0f });

    for (std::size_t i = 0; i + 2 < index_count; i += 3) {
        const auto i0 = indices[index_offset + i + 0];
        const auto i1 = indices[index_offset + i + 1];
        const auto i2 = indices[index_offset + i + 2];
        const glm::vec3 e1 = vertices[i1].position - vertices[i0].position;
        const glm::vec3 e2 = vertices[i2].position - vertices[i0].position;
        const glm::vec2 d1 = vertices[i1].uv - vertices[i0].uv;
        const glm::vec2 d2 = vertices[i2].uv - vertices[i0].uv;
        const float det    = d1.x * d2.y - d2.x * d1.y;
        if (std::abs(det) < 1e-8f) continue;
        const float inv      = 1.0f / det;
        const glm::vec3 sdir = (e1 * d2.y - e2 * d1.y) * inv;
        const glm::vec3 tdir = (e2 * d1.x - e1 * d2.x) * inv;
        tan1[i0 - base_vertex] += sdir;
        tan1[i1 - base_vertex] += sdir;
        tan1[i2 - base_vertex] += sdir;
        tan2[i0 - base_vertex] += tdir;
        tan2[i1 - base_vertex] += tdir;
        tan2[i2 - base_vertex] += tdir;
    }

    for (std::size_t k = 0; k < count; ++k) {
        auto& v               = vertices[base_vertex + k];
        const glm::vec3& n    = v.normal;
        const glm::vec3& t    = tan1[k];
        const glm::vec3 ortho = t - n * glm::dot(n, t);
        if (glm::dot(ortho, ortho) > 1e-8f) {
            const glm::vec3 nt = glm::normalize(ortho);
            const float w      = glm::dot(glm::cross(n, nt), tan2[k]) < 0.0f ? -1.0f : 1.0f;
            v.tangent          = glm::vec4{ nt, w };
        } else {
            const glm::vec3 up = std::abs(n.y) < 0.99f ? glm::vec3{ 0.0f, 1.0f, 0.0f } : glm::vec3{ 1.0f, 0.0f, 0.0f };
            v.tangent          = glm::vec4{ glm::normalize(glm::cross(up, n)), 1.0f };
        }
    }
}

void compute_mesh_bounds(vulchovy::render::MeshData& mesh) {
    if (mesh.vertices_.empty()) {
        mesh.bounds_min_ = glm::vec3{ 0.0f };
        mesh.bounds_max_ = glm::vec3{ 0.0f };
        return;
    }
    glm::vec3 min_p = mesh.vertices_[0].position;
    glm::vec3 max_p = mesh.vertices_[0].position;
    for (const auto& v : mesh.vertices_) {
        min_p = glm::min(min_p, v.position);
        max_p = glm::max(max_p, v.position);
    }
    mesh.bounds_min_ = min_p;
    mesh.bounds_max_ = max_p;
}

vulchovy::render::TextureData decode_rgba8_from_memory(
    const unsigned char* bytes,
    int size,
    bool srgb,
    vulchovy::render::TextureWrap wrap_u,
    vulchovy::render::TextureWrap wrap_v,
    vulchovy::render::TextureFilter min_f,
    vulchovy::render::TextureFilter mag_f) {
    if (bytes != nullptr && size >= 4) {
        const auto span = std::as_bytes(std::span{ bytes, static_cast<std::size_t>(size) });
        if (is_dds_bytes(span)) {
            return load_dds_from_memory(span, srgb, wrap_u, wrap_v, min_f, mag_f);
        }
    }
    stbi_set_flip_vertically_on_load(false);
    int w = 0, h = 0, channels = 0;
    unsigned char* pixels = stbi_load_from_memory(bytes, size, &w, &h, &channels, 4);
    if (!pixels || w <= 0 || h <= 0) {
        if (pixels) stbi_image_free(pixels);
        throw std::runtime_error("Failed to decode embedded texture image");
    }

    vulchovy::render::TextureData tex;
    tex.width_      = static_cast<std::uint32_t>(w);
    tex.height_     = static_cast<std::uint32_t>(h);
    tex.format_     = srgb ? vulchovy::render::TextureFormat::RGBA8_SRGB : vulchovy::render::TextureFormat::RGBA8_UNORM;
    tex.wrap_u_     = wrap_u;
    tex.wrap_v_     = wrap_v;
    tex.min_filter_ = min_f;
    tex.mag_filter_ = mag_f;
    const std::size_t byte_count = static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u;
    tex.pixels_.assign(pixels, pixels + byte_count);
    stbi_image_free(pixels);
    return tex;
}

vulchovy::render::TextureData decode_rgba8_from_file(
    const std::filesystem::path& path,
    bool srgb,
    vulchovy::render::TextureWrap wrap_u,
    vulchovy::render::TextureWrap wrap_v,
    vulchovy::render::TextureFilter min_f,
    vulchovy::render::TextureFilter mag_f) {
    if (base::lowercase_extension(path) == ".dds") {
        return load_dds_from_file(path, srgb, wrap_u, wrap_v, min_f, mag_f);
    }
    stbi_set_flip_vertically_on_load(false);
    int w = 0, h = 0, channels = 0;
    unsigned char* pixels = stbi_load(path.string().c_str(), &w, &h, &channels, 4);
    if (!pixels || w <= 0 || h <= 0) {
        if (pixels) stbi_image_free(pixels);
        throw std::runtime_error("Failed to load external texture image: " + path.string());
    }

    vulchovy::render::TextureData tex;
    tex.width_      = static_cast<std::uint32_t>(w);
    tex.height_     = static_cast<std::uint32_t>(h);
    tex.format_     = srgb ? vulchovy::render::TextureFormat::RGBA8_SRGB : vulchovy::render::TextureFormat::RGBA8_UNORM;
    tex.wrap_u_     = wrap_u;
    tex.wrap_v_     = wrap_v;
    tex.min_filter_ = min_f;
    tex.mag_filter_ = mag_f;
    const std::size_t byte_count = static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u;
    tex.pixels_.assign(pixels, pixels + byte_count);
    stbi_image_free(pixels);
    return tex;
}

} // namespace apps::asset_import
