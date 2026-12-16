#pragma once

#include "render/resources/mesh_data.h"
#include "render/resources/texture_data.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <vector>

namespace apps::asset_import {

void generate_missing_normals(std::vector<vulchovy::render::Vertex>& vertices, std::size_t base_vertex,
                              const std::vector<std::uint32_t>& indices, std::size_t index_offset, std::size_t index_count);

void generate_missing_tangents(std::vector<vulchovy::render::Vertex>& vertices, std::size_t base_vertex,
                               const std::vector<std::uint32_t>& indices, std::size_t index_offset, std::size_t index_count);

void compute_mesh_bounds(vulchovy::render::MeshData& mesh);

vulchovy::render::TextureData decode_rgba8_from_memory(
    const unsigned char* bytes,
    int size,
    bool srgb,
    vulchovy::render::TextureWrap wrap_u     = vulchovy::render::TextureWrap::Repeat,
    vulchovy::render::TextureWrap wrap_v     = vulchovy::render::TextureWrap::Repeat,
    vulchovy::render::TextureFilter min_f    = vulchovy::render::TextureFilter::Linear,
    vulchovy::render::TextureFilter mag_f    = vulchovy::render::TextureFilter::Linear);

vulchovy::render::TextureData decode_rgba8_from_file(
    const std::filesystem::path& path,
    bool srgb,
    vulchovy::render::TextureWrap wrap_u     = vulchovy::render::TextureWrap::Repeat,
    vulchovy::render::TextureWrap wrap_v     = vulchovy::render::TextureWrap::Repeat,
    vulchovy::render::TextureFilter min_f    = vulchovy::render::TextureFilter::Linear,
    vulchovy::render::TextureFilter mag_f    = vulchovy::render::TextureFilter::Linear);

} // namespace apps::asset_import
