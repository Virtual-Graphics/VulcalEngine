#include "asset_import/importers/gltf_asset_importer.h"

#include "asset/asset_library.h"
#include "asset/res/material_asset.h"
#include "asset/res/mesh_asset.h"
#include "asset/res/prefab_asset.h"
#include "asset/res/texture_asset.h"
#include "asset_import/meta_data.h"
#include "base/logger.h"
#include "base/math.h"
#include "base/string_utils.h"
#include "scene/components.h"
#include "scene/scene.h"

#include <fastgltf/core.hpp>
#include <fastgltf/tools.hpp>
#include <fastgltf/types.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <stb_image.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace apps::asset_import {
namespace {

vulchovy::render::TextureWrap map_wrap(fastgltf::Wrap wrap) {
    switch (wrap) {
        case fastgltf::Wrap::Repeat:         return vulchovy::render::TextureWrap::Repeat;
        case fastgltf::Wrap::MirroredRepeat: return vulchovy::render::TextureWrap::MirroredRepeat;
        case fastgltf::Wrap::ClampToEdge:    return vulchovy::render::TextureWrap::ClampToEdge;
    }
    return vulchovy::render::TextureWrap::Repeat;
}

vulchovy::render::TextureFilter map_filter(fastgltf::Optional<fastgltf::Filter> filter) {
    if (!filter) return vulchovy::render::TextureFilter::Linear;
    switch (*filter) {
        case fastgltf::Filter::Nearest:
        case fastgltf::Filter::NearestMipMapNearest:
        case fastgltf::Filter::NearestMipMapLinear:
            return vulchovy::render::TextureFilter::Nearest;
        default:
            return vulchovy::render::TextureFilter::Linear;
    }
}

vulchovy::render::TextureData decode_image_bytes(const unsigned char* bytes, int size, bool srgb,
                                                 const fastgltf::Sampler* sampler) {
    stbi_set_flip_vertically_on_load(false);
    int w = 0, h = 0, channels = 0;
    unsigned char* pixels = stbi_load_from_memory(bytes, size, &w, &h, &channels, 4);
    if (!pixels || w <= 0 || h <= 0) {
        if (pixels) stbi_image_free(pixels);
        throw std::runtime_error("Failed to decode embedded glTF image");
    }

    vulchovy::render::TextureData tex;
    tex.width_  = static_cast<std::uint32_t>(w);
    tex.height_ = static_cast<std::uint32_t>(h);
    tex.format_ = srgb ? vulchovy::render::TextureFormat::RGBA8_SRGB : vulchovy::render::TextureFormat::RGBA8_UNORM;
    tex.wrap_u_ = sampler ? map_wrap(sampler->wrapS) : vulchovy::render::TextureWrap::Repeat;
    tex.wrap_v_ = sampler ? map_wrap(sampler->wrapT) : vulchovy::render::TextureWrap::Repeat;
    tex.min_filter_ = sampler ? map_filter(sampler->minFilter) : vulchovy::render::TextureFilter::Linear;
    tex.mag_filter_ = sampler ? map_filter(sampler->magFilter) : vulchovy::render::TextureFilter::Linear;
    const std::size_t byte_count = static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u;
    tex.pixels_.assign(pixels, pixels + byte_count);
    stbi_image_free(pixels);
    return tex;
}

vulchovy::render::TextureData load_gltf_texture(const fastgltf::Asset& asset, std::size_t texture_index, bool srgb,
                                                const std::filesystem::path& base_dir) {
    const auto& gltf_tex = asset.textures.at(texture_index);
    if (!gltf_tex.imageIndex) {
        throw std::runtime_error("glTF texture has no image index");
    }
    const auto& gltf_img = asset.images.at(*gltf_tex.imageIndex);
    const fastgltf::Sampler* sampler =
            gltf_tex.samplerIndex ? &asset.samplers.at(*gltf_tex.samplerIndex) : nullptr;

    vulchovy::render::TextureData result;
    bool loaded = false;

    std::visit(fastgltf::visitor{
        [&](const auto&) {},
        [&](const fastgltf::sources::URI& file_path) {
            if (file_path.fileByteOffset != 0 || !file_path.uri.isLocalPath()) {
                throw std::runtime_error("Unsupported glTF image URI");
            }
            const auto full_path = base_dir / file_path.uri.fspath();
            stbi_set_flip_vertically_on_load(false);
            int w = 0, h = 0, channels = 0;
            unsigned char* pixels = stbi_load(full_path.string().c_str(), &w, &h, &channels, 4);
            if (!pixels || w <= 0 || h <= 0) {
                if (pixels) stbi_image_free(pixels);
                throw std::runtime_error("Failed to load external glTF image: " + full_path.string());
            }
            result.width_      = static_cast<std::uint32_t>(w);
            result.height_     = static_cast<std::uint32_t>(h);
            result.format_     = srgb ? vulchovy::render::TextureFormat::RGBA8_SRGB : vulchovy::render::TextureFormat::RGBA8_UNORM;
            result.wrap_u_     = sampler ? map_wrap(sampler->wrapS) : vulchovy::render::TextureWrap::Repeat;
            result.wrap_v_     = sampler ? map_wrap(sampler->wrapT) : vulchovy::render::TextureWrap::Repeat;
            result.min_filter_ = sampler ? map_filter(sampler->minFilter) : vulchovy::render::TextureFilter::Linear;
            result.mag_filter_ = sampler ? map_filter(sampler->magFilter) : vulchovy::render::TextureFilter::Linear;
            const std::size_t byte_count = static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u;
            result.pixels_.assign(pixels, pixels + byte_count);
            stbi_image_free(pixels);
            loaded = true;
        },
        [&](const fastgltf::sources::Array& array) {
            result = decode_image_bytes(reinterpret_cast<const unsigned char*>(array.bytes.data()),
                                        static_cast<int>(array.bytes.size()), srgb, sampler);
            loaded = true;
        },
        [&](const fastgltf::sources::Vector& vec) {
            result = decode_image_bytes(reinterpret_cast<const unsigned char*>(vec.bytes.data()),
                                        static_cast<int>(vec.bytes.size()), srgb, sampler);
            loaded = true;
        },
        [&](const fastgltf::sources::ByteView& view) {
            result = decode_image_bytes(reinterpret_cast<const unsigned char*>(view.bytes.data()),
                                        static_cast<int>(view.bytes.size()), srgb, sampler);
            loaded = true;
        },
        [&](const fastgltf::sources::BufferView& view) {
            const auto& bv  = asset.bufferViews.at(view.bufferViewIndex);
            const auto& buf = asset.buffers.at(bv.bufferIndex);
            std::visit(fastgltf::visitor{
                [&](const auto&) {},
                [&](const fastgltf::sources::Array& arr) {
                    result = decode_image_bytes(reinterpret_cast<const unsigned char*>(arr.bytes.data() + bv.byteOffset),
                                                static_cast<int>(bv.byteLength), srgb, sampler);
                    loaded = true;
                },
                [&](const fastgltf::sources::Vector& vec) {
                    result = decode_image_bytes(reinterpret_cast<const unsigned char*>(vec.bytes.data() + bv.byteOffset),
                                                static_cast<int>(bv.byteLength), srgb, sampler);
                    loaded = true;
                },
                [&](const fastgltf::sources::ByteView& bv_data) {
                    result = decode_image_bytes(reinterpret_cast<const unsigned char*>(bv_data.bytes.data() + bv.byteOffset),
                                                static_cast<int>(bv.byteLength), srgb, sampler);
                    loaded = true;
                },
            }, buf.data);
        },
    }, gltf_img.data);

    if (!loaded) {
        throw std::runtime_error("Unsupported or empty glTF image data source");
    }
    return result;
}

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
        const float len2 = glm::dot(vertices[i].normal, vertices[i].normal);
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
        const float inv = 1.0f / det;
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
        auto& v            = vertices[base_vertex + k];
        const glm::vec3& n = v.normal;
        const glm::vec3& t = tan1[k];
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

vulchovy::render::AlphaMode map_alpha_mode(fastgltf::AlphaMode mode) {
    switch (mode) {
        case fastgltf::AlphaMode::Opaque: return vulchovy::render::AlphaMode::Opaque;
        case fastgltf::AlphaMode::Mask:   return vulchovy::render::AlphaMode::Mask;
        case fastgltf::AlphaMode::Blend:  return vulchovy::render::AlphaMode::Blend;
    }
    return vulchovy::render::AlphaMode::Opaque;
}

} // namespace

vulcal::asset::PrefabAssetID GltfAssetImporter::import(
    const std::filesystem::path& source_file,
    const std::filesystem::path& project_dir,
    const std::filesystem::path& runtime_asset_dir
) {
    base::log::debug(
        "[asset][import][gltf] importing {} (project: {}, runtime: {})",
        source_file.string(),
        project_dir.string(),
        runtime_asset_dir.string()
    );

    const auto extension = base::lowercase_extension(source_file);
    if (extension != ".gltf" && extension != ".glb") {
        throw std::invalid_argument("Unsupported glTF source extension: " + extension);
    }
    validate_source_file(source_file, project_dir, extension, "glTF");

    auto data_buffer = fastgltf::GltfDataBuffer::FromPath(source_file);
    if (data_buffer.error() != fastgltf::Error::None) {
        throw std::runtime_error("Could not read glTF file: " + source_file.string());
    }

    fastgltf::Parser parser(fastgltf::Extensions::KHR_lights_punctual);
    constexpr auto options = fastgltf::Options::LoadExternalBuffers |
                             fastgltf::Options::LoadExternalImages |
                             fastgltf::Options::DecomposeNodeMatrices;

    auto loaded = parser.loadGltf(data_buffer.get(), source_file.parent_path(), options);
    if (loaded.error() != fastgltf::Error::None) {
        throw std::runtime_error("Failed to parse glTF file " + source_file.string() + ": " +
                                 std::string(fastgltf::getErrorMessage(loaded.error())));
    }
    const auto& asset = loaded.get();

    const auto meta_path = metadata_path(source_file);
    auto metadata        = metadata_for_source(source_file, vulcal::asset::AssetType::Prefab);
    const vulcal::asset::PrefabAssetID prefab_id{ metadata.id };

    std::filesystem::create_directories(runtime_asset_dir);
    const vulcal::asset::AssetLibrary library{ runtime_asset_dir };

    // 1. Export textures on demand (keyed by texture index + color space).
    std::unordered_map<std::string, vulcal::asset::TextureAssetID> imported_textures;
    auto import_texture = [&](std::size_t tex_index, bool srgb) -> vulcal::asset::TextureAssetID {
        const std::string key = "texture:" + std::to_string(tex_index) + (srgb ? ":srgb" : ":linear");
        if (const auto it = imported_textures.find(key); it != imported_textures.end()) {
            return it->second;
        }
        const auto tex_data = load_gltf_texture(asset, tex_index, srgb, source_file.parent_path());
        const vulcal::asset::TextureAssetID id{ sub_asset_id(metadata, key, vulcal::asset::AssetType::Texture) };
        vulcal::asset::TextureAsset::write(library.texture_path(id), tex_data);
        imported_textures.emplace(key, id);
        return id;
    };

    // 2. Export materials.
    std::vector<vulcal::asset::MaterialAssetID> material_ids;
    material_ids.reserve(asset.materials.size());
    for (std::size_t i = 0; i < asset.materials.size(); ++i) {
        const auto& src = asset.materials[i];
        vulcal::asset::MaterialData mat;
        mat.base_color_factor_  = { src.pbrData.baseColorFactor[0], src.pbrData.baseColorFactor[1],
                                    src.pbrData.baseColorFactor[2], src.pbrData.baseColorFactor[3] };
        mat.metallic_factor_    = src.pbrData.metallicFactor;
        mat.roughness_factor_   = src.pbrData.roughnessFactor;
        mat.emissive_factor_    = { src.emissiveFactor[0], src.emissiveFactor[1], src.emissiveFactor[2] };
        mat.alpha_mode_         = map_alpha_mode(src.alphaMode);
        mat.alpha_cutoff_       = src.alphaCutoff;
        mat.double_sided_       = src.doubleSided;

        if (src.pbrData.baseColorTexture) {
            mat.base_color_texture_ = import_texture(src.pbrData.baseColorTexture->textureIndex, true);
        }
        if (src.pbrData.metallicRoughnessTexture) {
            mat.metallic_roughness_texture_ = import_texture(src.pbrData.metallicRoughnessTexture->textureIndex, false);
        }
        if (src.normalTexture) {
            mat.normal_scale_   = src.normalTexture->scale;
            mat.normal_texture_ = import_texture(src.normalTexture->textureIndex, false);
        }
        if (src.occlusionTexture) {
            mat.occlusion_strength_ = src.occlusionTexture->strength;
            mat.occlusion_texture_  = import_texture(src.occlusionTexture->textureIndex, false);
        }
        if (src.emissiveTexture) {
            mat.emissive_texture_ = import_texture(src.emissiveTexture->textureIndex, true);
        }

        const std::string key = "material:" + std::to_string(i);
        const vulcal::asset::MaterialAssetID id{ sub_asset_id(metadata, key, vulcal::asset::AssetType::Material) };
        vulcal::asset::MaterialAsset::write(library.material_path(id), mat);
        material_ids.push_back(id);
    }

    // 3. Export meshes (combining primitives into SubMeshes + material slots).
    struct ImportedMesh {
        vulcal::asset::MeshAssetID id;
        std::vector<vulcal::asset::MaterialAssetID> material_slots;
    };
    std::vector<ImportedMesh> imported_meshes(asset.meshes.size());

    for (std::size_t mesh_idx = 0; mesh_idx < asset.meshes.size(); ++mesh_idx) {
        const auto& src_mesh = asset.meshes[mesh_idx];
        vulchovy::render::MeshData mesh_data;
        std::vector<vulcal::asset::MaterialAssetID> slots;
        bool has_bounds = false;

        for (const auto& prim: src_mesh.primitives) {
            if (prim.type != fastgltf::PrimitiveType::Triangles) continue;
            const auto pos_attr = prim.findAttribute("POSITION");
            if (pos_attr == prim.attributes.end()) continue;

            const auto& pos_acc        = asset.accessors.at(pos_attr->accessorIndex);
            const std::size_t base_vtx = mesh_data.vertices_.size();
            mesh_data.vertices_.resize(base_vtx + pos_acc.count);

            fastgltf::iterateAccessorWithIndex<fastgltf::math::fvec3>(asset, pos_acc, [&](fastgltf::math::fvec3 p, std::size_t idx) {
                const glm::vec3 pos{ p.x(), p.y(), p.z() };
                mesh_data.vertices_[base_vtx + idx].position = pos;
                if (!has_bounds) {
                    mesh_data.bounds_min_ = pos;
                    mesh_data.bounds_max_ = pos;
                    has_bounds            = true;
                } else {
                    mesh_data.bounds_min_ = glm::min(mesh_data.bounds_min_, pos);
                    mesh_data.bounds_max_ = glm::max(mesh_data.bounds_max_, pos);
                }
            });

            bool has_normals = false;
            if (const auto norm_attr = prim.findAttribute("NORMAL"); norm_attr != prim.attributes.end()) {
                const auto& norm_acc = asset.accessors.at(norm_attr->accessorIndex);
                if (norm_acc.count == pos_acc.count) {
                    fastgltf::iterateAccessorWithIndex<fastgltf::math::fvec3>(
                            asset, norm_acc, [&](fastgltf::math::fvec3 n, std::size_t idx) {
                                mesh_data.vertices_[base_vtx + idx].normal = glm::vec3{ n.x(), n.y(), n.z() };
                            });
                    has_normals = true;
                }
            }

            if (const auto uv_attr = prim.findAttribute("TEXCOORD_0"); uv_attr != prim.attributes.end()) {
                const auto& uv_acc = asset.accessors.at(uv_attr->accessorIndex);
                if (uv_acc.count == pos_acc.count) {
                    fastgltf::iterateAccessorWithIndex<fastgltf::math::fvec2>(
                            asset, uv_acc, [&](fastgltf::math::fvec2 uv, std::size_t idx) {
                                mesh_data.vertices_[base_vtx + idx].uv = glm::vec2{ uv.x(), uv.y() };
                            });
                }
            }

            bool has_tangents = false;
            if (const auto tan_attr = prim.findAttribute("TANGENT"); tan_attr != prim.attributes.end()) {
                const auto& tan_acc = asset.accessors.at(tan_attr->accessorIndex);
                if (tan_acc.count == pos_acc.count) {
                    fastgltf::iterateAccessorWithIndex<fastgltf::math::fvec4>(
                            asset, tan_acc, [&](fastgltf::math::fvec4 t, std::size_t idx) {
                                mesh_data.vertices_[base_vtx + idx].tangent = glm::vec4{ t.x(), t.y(), t.z(), t.w() };
                            });
                    has_tangents = true;
                }
            }

            const std::size_t index_offset = mesh_data.indices_.size();
            if (prim.indicesAccessor) {
                const auto& idx_acc = asset.accessors.at(*prim.indicesAccessor);
                mesh_data.indices_.reserve(index_offset + idx_acc.count);
                fastgltf::iterateAccessor<std::uint32_t>(asset, idx_acc, [&](std::uint32_t idx) {
                    mesh_data.indices_.push_back(static_cast<std::uint32_t>(base_vtx) + idx);
                });
            } else {
                mesh_data.indices_.reserve(index_offset + pos_acc.count);
                for (std::size_t k = 0; k < pos_acc.count; ++k) {
                    mesh_data.indices_.push_back(static_cast<std::uint32_t>(base_vtx + k));
                }
            }
            const std::size_t index_count = mesh_data.indices_.size() - index_offset;
            if (index_count == 0) continue;

            if (!has_normals) {
                generate_missing_normals(mesh_data.vertices_, base_vtx, mesh_data.indices_, index_offset, index_count);
            }
            if (!has_tangents) {
                generate_missing_tangents(mesh_data.vertices_, base_vtx, mesh_data.indices_, index_offset, index_count);
            }

            const auto slot_index = static_cast<std::uint32_t>(slots.size());
            const auto mat_id     = prim.materialIndex ? material_ids.at(*prim.materialIndex) : vulcal::asset::MaterialAssetID{};
            slots.push_back(mat_id);
            mesh_data.submeshes_.push_back({
                .index_offset_  = static_cast<std::uint32_t>(index_offset),
                .index_count_   = static_cast<std::uint32_t>(index_count),
                .material_slot_ = slot_index,
            });
        }

        if (!mesh_data.vertices_.empty() && !mesh_data.indices_.empty()) {
            const std::string key = "mesh:" + std::to_string(mesh_idx);
            const vulcal::asset::MeshAssetID id{ sub_asset_id(metadata, key, vulcal::asset::AssetType::Mesh) };
            vulcal::asset::MeshAsset::write(library.mesh_path(id), mesh_data);
            imported_meshes[mesh_idx] = ImportedMesh{ id, std::move(slots) };
        }
    }

    // 4. Build Prefab scene hierarchy from the default glTF scene.
    vulcal::scene::Scene prefab_scene;

    auto build_node = [&](auto&& self, std::size_t node_idx, vulcal::scene::Entity parent) -> void {
        const auto& node = asset.nodes.at(node_idx);
        const std::string name =
                node.name.empty() ? ("Node_" + std::to_string(node_idx)) : std::string(node.name);
        auto entity = prefab_scene.create_entity(name);
        if (parent) prefab_scene.set_parent(entity, parent, false);

        auto& transform = entity.get_component<vulcal::scene::TransformComponent>();
        std::visit(fastgltf::visitor{
            [&](const fastgltf::TRS& trs) {
                transform.translation_ = { trs.translation[0], trs.translation[1], trs.translation[2] };
                transform.rotation_    = base::math::safe_normalize(
                        glm::quat{ trs.rotation[3], trs.rotation[0], trs.rotation[1], trs.rotation[2] });
                transform.scale_       = { trs.scale[0], trs.scale[1], trs.scale[2] };
            },
            [&](const fastgltf::math::fmat4x4& mat) {
                glm::mat4 m{ 1.0f };
                for (int c = 0; c < 4; ++c) {
                    for (int r = 0; r < 4; ++r) {
                        m[c][r] = mat[c][r];
                    }
                }
                if (const auto trs = base::math::decompose_trs(m)) {
                    transform.translation_ = trs->translation_;
                    transform.rotation_    = trs->rotation_;
                    transform.scale_       = trs->scale_;
                }
            },
        }, node.transform);

        if (node.meshIndex && !imported_meshes[*node.meshIndex].id.is_nil()) {
            const auto& mesh_ref = imported_meshes[*node.meshIndex];
            auto& renderer       = entity.add_component<vulcal::scene::MeshRendererComponent>();
            renderer.mesh_asset_id_ = mesh_ref.id;
            if (!mesh_ref.material_slots.empty()) {
                renderer.material_asset_id_ = mesh_ref.material_slots[0];
                renderer.material_slots_    = mesh_ref.material_slots;
            }
        }

        if (node.cameraIndex) {
            const auto& src_cam = asset.cameras.at(*node.cameraIndex);
            auto& cam           = entity.add_component<vulcal::scene::CameraComponent>();
            cam.primary_        = false;
            std::visit(fastgltf::visitor{
                [&](const fastgltf::Camera::Perspective& p) {
                    cam.projection_type_   = vulcal::scene::CameraComponent::ProjectionType::Perspective;
                    cam.perspective_fov_y_ = p.yfov;
                    cam.perspective_near_  = p.znear;
                    if (p.zfar) cam.perspective_far_ = *p.zfar;
                },
                [&](const fastgltf::Camera::Orthographic& o) {
                    cam.projection_type_     = vulcal::scene::CameraComponent::ProjectionType::Orthographic;
                    cam.orthographic_left_   = -o.xmag;
                    cam.orthographic_right_  = o.xmag;
                    cam.orthographic_bottom_ = -o.ymag;
                    cam.orthographic_top_    = o.ymag;
                    cam.orthographic_near_   = o.znear;
                    cam.orthographic_far_    = o.zfar;
                },
            }, src_cam.camera);
        }

        if (node.lightIndex) {
            const auto& src_light = asset.lights.at(*node.lightIndex);
            if (src_light.type == fastgltf::LightType::Directional || src_light.type == fastgltf::LightType::Point) {
                auto& light      = entity.add_component<vulcal::scene::LightComponent>();
                light.type_      = src_light.type == fastgltf::LightType::Directional
                                       ? vulcal::scene::LightType::Directional
                                       : vulcal::scene::LightType::Point;
                light.color_     = { src_light.color[0], src_light.color[1], src_light.color[2] };
                light.intensity_ = src_light.intensity;
                if (src_light.range) light.range_ = *src_light.range;
            }
        }

        for (const auto child_idx: node.children) {
            self(self, child_idx, entity);
        }
    };

    const std::size_t scene_index = asset.defaultScene.value_or(0);
    if (!asset.scenes.empty() && scene_index < asset.scenes.size()) {
        const auto& gltf_scene = asset.scenes[scene_index];
        vulcal::scene::Entity root_parent;
        if (gltf_scene.nodeIndices.size() != 1) {
            root_parent = prefab_scene.create_entity(source_file.stem().string());
        }
        for (const auto root_idx: gltf_scene.nodeIndices) {
            build_node(build_node, root_idx, root_parent);
        }
    } else if (!asset.nodes.empty()) {
        auto root_parent = prefab_scene.create_entity(source_file.stem().string());
        for (std::size_t i = 0; i < asset.nodes.size(); ++i) {
            build_node(build_node, i, root_parent);
        }
    } else {
        throw std::runtime_error("glTF file contains no scenes or nodes: " + source_file.string());
    }

    const auto prefab_data = vulcal::asset::PrefabAsset::from_scene(prefab_scene);
    vulcal::asset::PrefabAsset::write(library.prefab_path(prefab_id), prefab_data);
    write_metadata(meta_path, metadata);

    base::log::info(
        "[asset][import][gltf] imported {} as prefab {} ({} meshes, {} materials, {} textures)",
        source_file.string(),
        prefab_id.to_string(),
        asset.meshes.size(),
        material_ids.size(),
        imported_textures.size()
    );
    return prefab_id;
}

} // namespace apps::asset_import
