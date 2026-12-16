#include "asset/res/mesh_asset.h"

#include "base/binary_io.h"
#include "base/logger.h"
#include "base/path_utils.h"
#include "resource/directory_provider.h"

#include <array>
#include <cstdint>
#include <fstream>
#include <sstream>
#include <limits>
#include <stdexcept>
#include <string>

namespace vulcal::asset {
namespace {

constexpr std::array<char, 8> magic{ 'V', 'U', 'L', 'M', 'E', 'S', 'H', '\0' };
constexpr std::uint32_t version     = 1;
// magic(8) + version(4) + vertex_count(8) + index_count(8) + submesh_count(8) + bounds_min(12) + bounds_max(12) = 60
constexpr std::uint64_t header_size  = 60;
constexpr std::uint64_t vertex_size  = 48; // pos(12) + normal(12) + uv(8) + tangent(16)
constexpr std::uint64_t index_size   = 4;
constexpr std::uint64_t submesh_size = 12; // offset(4) + count(4) + material_slot(4)

std::uint64_t expected_file_size(std::uint64_t vertex_count, std::uint64_t index_count, std::uint64_t submesh_count) {
    constexpr auto max = std::numeric_limits<std::uint64_t>::max();
    if (vertex_count > (max - header_size) / vertex_size) {
        throw std::runtime_error("Runtime mesh is too large");
    }
    const auto vertices_size = vertex_count * vertex_size;
    if (index_count > (max - header_size - vertices_size) / index_size) {
        throw std::runtime_error("Runtime mesh is too large");
    }
    const auto indices_size = index_count * index_size;
    if (submesh_count > (max - header_size - vertices_size - indices_size) / submesh_size) {
        throw std::runtime_error("Runtime mesh is too large");
    }
    return header_size + vertices_size + indices_size + submesh_count * submesh_size;
}

} // namespace

vulchovy::render::MeshData MeshAsset::read(const std::filesystem::path& path) {
    base::log::debug("[asset][mesh] reading {}", path.string());
    const auto absolute = std::filesystem::absolute(path);
    const resource::DirectoryProvider resources(absolute.parent_path());
    return read(resources.read_binary(base::path_to_utf8(absolute.filename())));
}

vulchovy::render::MeshData MeshAsset::read(std::span<const std::byte> data) {
    const std::string bytes(reinterpret_cast<const char*>(data.data()), data.size());
    std::istringstream input(bytes, std::ios::binary);
    std::array<char, magic.size()> file_magic{};
    if (!input) {
        throw std::runtime_error("Could not read runtime mesh data");
    }

    input.read(file_magic.data(), static_cast<std::streamsize>(file_magic.size()));
    if (!input || file_magic != magic) {
        throw std::runtime_error("Invalid runtime mesh data");
    }

    if (base::binary::read_u32_le(input) != version) {
        throw std::runtime_error("Unsupported runtime mesh version");
    }

    const auto vertex_count  = base::binary::read_u64_le(input);
    const auto index_count   = base::binary::read_u64_le(input);
    const auto submesh_count = base::binary::read_u64_le(input);
    const glm::vec3 bounds_min{ base::binary::read_float_le(input), base::binary::read_float_le(input), base::binary::read_float_le(input) };
    const glm::vec3 bounds_max{ base::binary::read_float_le(input), base::binary::read_float_le(input), base::binary::read_float_le(input) };
    const auto expected_size = expected_file_size(vertex_count, index_count, submesh_count);

    if (data.size() != expected_size || vertex_count > std::numeric_limits<std::size_t>::max() ||
        index_count > std::numeric_limits<std::size_t>::max() || submesh_count > std::numeric_limits<std::size_t>::max()) {
        throw std::runtime_error("Invalid runtime mesh size");
    }

    vulchovy::render::MeshData mesh;
    mesh.bounds_min_ = bounds_min;
    mesh.bounds_max_ = bounds_max;
    mesh.vertices_.reserve(static_cast<std::size_t>(vertex_count));
    mesh.indices_.reserve(static_cast<std::size_t>(index_count));
    mesh.submeshes_.reserve(static_cast<std::size_t>(submesh_count));
    for (std::uint64_t i = 0; i < vertex_count; ++i) {
        mesh.vertices_.push_back({
            { base::binary::read_float_le(input), base::binary::read_float_le(input), base::binary::read_float_le(input) },
            { base::binary::read_float_le(input), base::binary::read_float_le(input), base::binary::read_float_le(input) },
            { base::binary::read_float_le(input), base::binary::read_float_le(input) },
            { base::binary::read_float_le(input), base::binary::read_float_le(input), base::binary::read_float_le(input), base::binary::read_float_le(input) },
        });
    }

    for (std::uint64_t i = 0; i < index_count; ++i) {
        const auto index = base::binary::read_u32_le(input);
        if (index >= vertex_count) {
            throw std::runtime_error("Runtime mesh index is outside the vertex array");
        }
        mesh.indices_.push_back(index);
    }

    for (std::uint64_t i = 0; i < submesh_count; ++i) {
        const auto offset = base::binary::read_u32_le(input);
        const auto count  = base::binary::read_u32_le(input);
        const auto slot   = base::binary::read_u32_le(input);
        if (static_cast<std::uint64_t>(offset) + count > index_count) {
            throw std::runtime_error("Runtime mesh submesh range is outside the index array");
        }
        mesh.submeshes_.push_back({ offset, count, slot });
    }
    base::log::debug("[asset][mesh] read runtime data (version {}, {} bytes, {} vertices, {} indices, {} submeshes)", version, expected_size,
                     mesh.vertices_.size(), mesh.indices_.size(), mesh.submeshes_.size());
    return mesh;
}

void MeshAsset::write(const std::filesystem::path& path, const vulchovy::render::MeshData& mesh) {
    base::log::debug("[asset][mesh] writing {} (version {}, {} vertices, {} indices, {} submeshes)", path.string(), version,
                     mesh.vertices_.size(), mesh.indices_.size(), mesh.submeshes_.size());

    for (const auto index: mesh.indices_) {
        if (index >= mesh.vertices_.size()) throw std::invalid_argument("Mesh index is outside the vertex array");
    }
    for (const auto& sub: mesh.submeshes_) {
        if (static_cast<std::uint64_t>(sub.index_offset_) + sub.index_count_ > mesh.indices_.size()) {
            throw std::invalid_argument("Mesh submesh range is outside the index array");
        }
    }

    if (!path.parent_path().empty()) {
        std::filesystem::create_directories(path.parent_path());
    }

    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) {
        throw std::runtime_error("Could not create runtime mesh file: " + path.string());
    }

    output.write(magic.data(), static_cast<std::streamsize>(magic.size()));
    base::binary::write_u32_le(output, version);
    base::binary::write_u64_le(output, mesh.vertices_.size());
    base::binary::write_u64_le(output, mesh.indices_.size());
    base::binary::write_u64_le(output, mesh.submeshes_.size());
    for (const float f: { mesh.bounds_min_.x, mesh.bounds_min_.y, mesh.bounds_min_.z,
                          mesh.bounds_max_.x, mesh.bounds_max_.y, mesh.bounds_max_.z }) {
        base::binary::write_float_le(output, f);
    }
    for (const auto& vertex: mesh.vertices_) {
        base::binary::write_float_le(output, vertex.position.x);
        base::binary::write_float_le(output, vertex.position.y);
        base::binary::write_float_le(output, vertex.position.z);
        base::binary::write_float_le(output, vertex.normal.x);
        base::binary::write_float_le(output, vertex.normal.y);
        base::binary::write_float_le(output, vertex.normal.z);
        base::binary::write_float_le(output, vertex.uv.x);
        base::binary::write_float_le(output, vertex.uv.y);
        base::binary::write_float_le(output, vertex.tangent.x);
        base::binary::write_float_le(output, vertex.tangent.y);
        base::binary::write_float_le(output, vertex.tangent.z);
        base::binary::write_float_le(output, vertex.tangent.w);
    }
    for (const auto index: mesh.indices_) {
        base::binary::write_u32_le(output, index);
    }
    for (const auto& sub: mesh.submeshes_) {
        base::binary::write_u32_le(output, sub.index_offset_);
        base::binary::write_u32_le(output, sub.index_count_);
        base::binary::write_u32_le(output, sub.material_slot_);
    }

    if (!output) {
        throw std::runtime_error("Could not write runtime mesh file: " + path.string());
    }
}

} // namespace vulcal::asset
