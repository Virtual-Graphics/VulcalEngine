#include "asset_import/importers/fbx_asset_importer.h"

#include "asset/asset_library.h"
#include "asset/res/material_asset.h"
#include "asset/res/mesh_asset.h"
#include "asset/res/prefab_asset.h"
#include "asset/res/texture_asset.h"
#include "asset_import/importers/model_import_utils.h"
#include "asset_import/meta_data.h"
#include "base/logger.h"
#include "base/math.h"
#include "base/path_utils.h"
#include "base/string_utils.h"
#include "render/resources/mesh_data.h"
#include "render/resources/texture_data.h"
#include "scene/components.h"
#include "scene/scene.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <ufbx.h>

namespace apps::asset_import {
namespace {

vulchovy::render::TextureWrap map_wrap(ufbx_wrap_mode mode) {
    switch (mode) {
        case UFBX_WRAP_CLAMP:  return vulchovy::render::TextureWrap::ClampToEdge;
        case UFBX_WRAP_REPEAT:
        default:               return vulchovy::render::TextureWrap::Repeat;
    }
}

std::string ufbx_str(const ufbx_string& s) {
    return (s.data && s.length > 0) ? std::string(s.data, s.length) : std::string{};
}

glm::vec3 to_vec3(const ufbx_vec3& v) {
    return { static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z) };
}

glm::vec2 to_vec2(const ufbx_vec2& v) {
    return { static_cast<float>(v.x), static_cast<float>(v.y) };
}

glm::quat to_quat(const ufbx_quat& q) {
    return base::math::safe_normalize(glm::quat{
        static_cast<float>(q.w),
        static_cast<float>(q.x),
        static_cast<float>(q.y),
        static_cast<float>(q.z),
    });
}

std::filesystem::path resolve_external_texture_path(const ufbx_texture* tex, const std::filesystem::path& base_dir) {
    const std::string rel = ufbx_str(tex->relative_filename);
    const std::string abs = ufbx_str(tex->filename);

    std::vector<std::filesystem::path> candidates;
    if (!rel.empty()) {
        const auto rel_path = std::filesystem::path(rel);
        candidates.push_back(base_dir / rel_path);
        candidates.push_back(base_dir / rel_path.filename());
        candidates.push_back(base_dir / "textures" / rel_path.filename());
        candidates.push_back(base_dir / "Textures" / rel_path.filename());
    }
    if (!abs.empty()) {
        const auto abs_path = std::filesystem::path(abs);
        candidates.push_back(abs_path);
        candidates.push_back(base_dir / abs_path.filename());
        candidates.push_back(base_dir / "textures" / abs_path.filename());
        candidates.push_back(base_dir / "Textures" / abs_path.filename());
    }

    for (const auto& candidate : candidates) {
        std::error_code ec;
        if (!candidate.empty() && std::filesystem::is_regular_file(candidate, ec)) {
            return candidate;
        }
    }
    return {};
}

bool load_fbx_texture(const ufbx_texture* tex, bool srgb, const std::filesystem::path& base_dir,
                      vulchovy::render::TextureData& out) {
    if (!tex) return false;
    const auto wrap_u = map_wrap(tex->wrap_u);
    const auto wrap_v = map_wrap(tex->wrap_v);

    if (tex->content.data != nullptr && tex->content.size > 0) {
        out = decode_rgba8_from_memory(
            static_cast<const unsigned char*>(tex->content.data),
            static_cast<int>(tex->content.size),
            srgb, wrap_u, wrap_v);
        return true;
    }

    const auto external_path = resolve_external_texture_path(tex, base_dir);
    if (external_path.empty()) {
        base::log::warn("[asset][import][fbx] texture '{}' not found on disk and has no embedded data",
                        ufbx_str(tex->filename));
        return false;
    }
    out = decode_rgba8_from_file(external_path, srgb, wrap_u, wrap_v);
    return true;
}

} // namespace

vulcal::asset::PrefabAssetID FbxAssetImporter::import(
    const std::filesystem::path& source_file,
    const std::filesystem::path& project_dir,
    const std::filesystem::path& runtime_asset_dir
) {
    base::log::debug(
        "[asset][import][fbx] importing {} (project: {}, runtime: {})",
        source_file.string(),
        project_dir.string(),
        runtime_asset_dir.string()
    );

    const auto extension = base::lowercase_extension(source_file);
    if (extension != ".fbx") {
        throw std::invalid_argument("Unsupported FBX source extension: " + extension);
    }
    validate_source_file(source_file, project_dir, extension, "fbx");

    ufbx_load_opts opts{};
    opts.target_axes              = ufbx_axes_right_handed_y_up;
    opts.target_unit_meters       = 1.0f;
    opts.space_conversion         = UFBX_SPACE_CONVERSION_MODIFY_GEOMETRY;
    opts.generate_missing_normals = true;

    const std::string utf8_path = base::path_to_utf8(source_file);
    ufbx_error error{};
    std::unique_ptr<ufbx_scene, decltype(&ufbx_free_scene)> scene(
        ufbx_load_file(utf8_path.c_str(), &opts, &error),
        &ufbx_free_scene);
    if (!scene) {
        throw std::runtime_error("Failed to load FBX '" + source_file.string() + "': " +
                                 std::string(error.description.data, error.description.length));
    }

    std::filesystem::create_directories(runtime_asset_dir);
    const vulcal::asset::AssetLibrary library{ runtime_asset_dir };

    const auto meta_path = metadata_path(source_file);
    auto metadata        = metadata_for_source(source_file, vulcal::asset::AssetType::Prefab);
    const vulcal::asset::PrefabAssetID prefab_id{ metadata.id };
    const auto base_dir  = source_file.parent_path();

    // Cache textures by (ufbx_texture*, srgb) so identical textures aren't re-decoded or duplicated.
    struct TexKey {
        const ufbx_texture* tex = nullptr;
        bool srgb               = true;
        bool operator==(const TexKey&) const = default;
    };
    struct TexKeyHash {
        std::size_t operator()(const TexKey& k) const noexcept {
            return std::hash<const void*>{}(k.tex) ^ (std::hash<bool>{}(k.srgb) << 1);
        }
    };
    std::unordered_map<TexKey, vulcal::asset::TextureAssetID, TexKeyHash> imported_textures;

    auto import_texture = [&](const ufbx_texture* tex, bool srgb) -> vulcal::asset::TextureAssetID {
        if (!tex) return vulcal::asset::TextureAssetID{};
        const TexKey key{ tex, srgb };
        if (const auto it = imported_textures.find(key); it != imported_textures.end()) {
            return it->second;
        }
        vulchovy::render::TextureData tex_data;
        if (!load_fbx_texture(tex, srgb, base_dir, tex_data)) {
            return vulcal::asset::TextureAssetID{};
        }
        const std::string sub_key = "tex_" + std::to_string(tex->typed_id) + (srgb ? "_srgb" : "_linear");
        const auto uuid           = sub_asset_id(metadata, sub_key, vulcal::asset::AssetType::Texture);
        const vulcal::asset::TextureAssetID id{ uuid };
        vulcal::asset::TextureAsset::write(library.texture_path(id), tex_data);
        imported_textures.emplace(key, id);
        return id;
    };

    // 1. Import materials
    std::unordered_map<const ufbx_material*, vulcal::asset::MaterialAssetID> material_ids;
    material_ids.reserve(scene->materials.count);
    for (std::size_t i = 0; i < scene->materials.count; ++i) {
        const ufbx_material* src = scene->materials.data[i];
        vulcal::asset::MaterialData mat;

        // Base color (PBR first, fallback to legacy FBX diffuse)
        glm::vec3 base_rgb{ 1.0f };
        if (src->pbr.base_color.has_value) {
            base_rgb = to_vec3(src->pbr.base_color.value_vec3);
            if (src->pbr.base_factor.has_value) {
                base_rgb *= static_cast<float>(src->pbr.base_factor.value_real);
            }
        } else if (src->fbx.diffuse_color.has_value) {
            base_rgb = to_vec3(src->fbx.diffuse_color.value_vec3);
            if (src->fbx.diffuse_factor.has_value) {
                base_rgb *= static_cast<float>(src->fbx.diffuse_factor.value_real);
            }
        }

        float opacity = 1.0f;
        if (src->features.opacity.enabled) {
            if (src->pbr.opacity.has_value) {
                opacity = std::clamp(static_cast<float>(src->pbr.opacity.value_real), 0.0f, 1.0f);
            } else if (src->fbx.transparency_factor.has_value) {
                float t = static_cast<float>(src->fbx.transparency_factor.value_real);
                if (src->fbx.transparency_color.has_value) {
                    const glm::vec3 tc = to_vec3(src->fbx.transparency_color.value_vec3);
                    t *= std::max({ tc.r, tc.g, tc.b });
                } else {
                    t = 0.0f;
                }
                opacity = std::clamp(1.0f - t, 0.0f, 1.0f);
            }
        }
        mat.base_color_factor_ = glm::vec4{ base_rgb, opacity };

        if (src->pbr.metalness.has_value) {
            mat.metallic_factor_ = std::clamp(static_cast<float>(src->pbr.metalness.value_real), 0.0f, 1.0f);
        } else {
            mat.metallic_factor_ = 0.0f;
        }

        if (src->pbr.roughness.has_value) {
            mat.roughness_factor_ = std::clamp(static_cast<float>(src->pbr.roughness.value_real), 0.04f, 1.0f);
        } else if (src->fbx.specular_exponent.has_value) {
            const float shininess = std::max(static_cast<float>(src->fbx.specular_exponent.value_real), 0.0f);
            mat.roughness_factor_ = std::clamp(std::sqrt(2.0f / (shininess + 2.0f)), 0.04f, 1.0f);
        } else {
            mat.roughness_factor_ = 0.5f;
        }

        if (src->pbr.emission_color.has_value) {
            glm::vec3 em = to_vec3(src->pbr.emission_color.value_vec3);
            if (src->pbr.emission_factor.has_value) {
                em *= static_cast<float>(src->pbr.emission_factor.value_real);
            }
            mat.emissive_factor_ = em;
        } else if (src->fbx.emission_color.has_value) {
            glm::vec3 em = to_vec3(src->fbx.emission_color.value_vec3);
            if (src->fbx.emission_factor.has_value) {
                em *= static_cast<float>(src->fbx.emission_factor.value_real);
            }
            mat.emissive_factor_ = em;
        }

        mat.double_sided_ = src->features.double_sided.enabled;
        if (opacity < 0.999f) {
            mat.alpha_mode_ = vulchovy::render::AlphaMode::Blend;
        } else if (src->pbr.opacity.texture != nullptr) {
            mat.alpha_mode_ = vulchovy::render::AlphaMode::Mask;
        }

        // Textures
        const ufbx_texture* base_tex = src->pbr.base_color.texture ? src->pbr.base_color.texture : src->fbx.diffuse_color.texture;
        mat.base_color_texture_      = import_texture(base_tex, true);

        const ufbx_texture* norm_tex = src->pbr.normal_map.texture ? src->pbr.normal_map.texture : src->fbx.normal_map.texture;
        mat.normal_texture_          = import_texture(norm_tex, false);

        mat.occlusion_texture_       = import_texture(src->pbr.ambient_occlusion.texture, false);

        const ufbx_texture* em_tex   = src->pbr.emission_color.texture ? src->pbr.emission_color.texture : src->fbx.emission_color.texture;
        mat.emissive_texture_        = import_texture(em_tex, true);

        // Metallic-Roughness texture (glTF packing: G = roughness, B = metallic)
        const ufbx_texture* metal_tex = src->pbr.metalness.texture;
        const ufbx_texture* rough_tex = src->pbr.roughness.texture;
        if (metal_tex && rough_tex && metal_tex == rough_tex) {
            mat.metallic_roughness_texture_ = import_texture(metal_tex, false);
        } else if (metal_tex || rough_tex) {
            vulchovy::render::TextureData metal_data;
            vulchovy::render::TextureData rough_data;
            const bool has_metal = load_fbx_texture(metal_tex, false, base_dir, metal_data) &&
                                   !vulchovy::render::is_compressed_texture_format(metal_data.format_);
            const bool has_rough = load_fbx_texture(rough_tex, false, base_dir, rough_data) &&
                                   !vulchovy::render::is_compressed_texture_format(rough_data.format_);
            if (has_metal || has_rough) {
                const auto& ref = has_rough ? rough_data : metal_data;
                vulchovy::render::TextureData packed;
                packed.width_  = ref.width_;
                packed.height_ = ref.height_;
                packed.format_ = vulchovy::render::TextureFormat::RGBA8_UNORM;
                packed.wrap_u_ = ref.wrap_u_;
                packed.wrap_v_ = ref.wrap_v_;
                packed.pixels_.resize(static_cast<std::size_t>(packed.width_) * packed.height_ * 4u, 255u);
                for (std::uint32_t y = 0; y < packed.height_; ++y) {
                    for (std::uint32_t x = 0; x < packed.width_; ++x) {
                        const std::size_t dst_i = (static_cast<std::size_t>(y) * packed.width_ + x) * 4u;
                        std::uint8_t r_val      = 255u;
                        std::uint8_t m_val      = 255u;
                        if (has_rough) {
                            const std::uint32_t sx = x * rough_data.width_ / packed.width_;
                            const std::uint32_t sy = y * rough_data.height_ / packed.height_;
                            r_val                  = rough_data.pixels_[(static_cast<std::size_t>(sy) * rough_data.width_ + sx) * 4u + 1u];
                        }
                        if (has_metal) {
                            const std::uint32_t sx = x * metal_data.width_ / packed.width_;
                            const std::uint32_t sy = y * metal_data.height_ / packed.height_;
                            m_val                  = metal_data.pixels_[(static_cast<std::size_t>(sy) * metal_data.width_ + sx) * 4u + 2u];
                        }
                        packed.pixels_[dst_i + 0] = 255u;
                        packed.pixels_[dst_i + 1] = r_val;
                        packed.pixels_[dst_i + 2] = m_val;
                        packed.pixels_[dst_i + 3] = 255u;
                    }
                }
                const std::string sub_key = "tex_mr_" + std::to_string(i);
                const auto uuid           = sub_asset_id(metadata, sub_key, vulcal::asset::AssetType::Texture);
                const vulcal::asset::TextureAssetID mr_id{ uuid };
                vulcal::asset::TextureAsset::write(library.texture_path(mr_id), packed);
                mat.metallic_roughness_texture_ = mr_id;
            }
        }

        const std::string sub_key = "mat_" + std::to_string(i);
        const auto uuid           = sub_asset_id(metadata, sub_key, vulcal::asset::AssetType::Material);
        const vulcal::asset::MaterialAssetID id{ uuid };
        vulcal::asset::MaterialAsset::write(library.material_path(id), mat);
        material_ids.emplace(src, id);
    }

    // Default fallback material if a mesh has no materials
    vulcal::asset::MaterialAssetID default_material_id{};
    auto ensure_default_material = [&]() -> vulcal::asset::MaterialAssetID {
        if (default_material_id.is_nil()) {
            const auto uuid     = sub_asset_id(metadata, "mat_default", vulcal::asset::AssetType::Material);
            default_material_id = vulcal::asset::MaterialAssetID{ uuid };
            vulcal::asset::MaterialAsset::write(library.material_path(default_material_id), vulcal::asset::MaterialData{});
        }
        return default_material_id;
    };

    // 2. Import meshes (split by ufbx_mesh_part into SubMeshes)
    struct ImportedMesh {
        vulcal::asset::MeshAssetID mesh_id;
        std::vector<std::uint32_t> part_material_indices; // maps SubMesh material_slot -> node/mesh material index
    };
    std::unordered_map<const ufbx_mesh*, ImportedMesh> imported_meshes;
    imported_meshes.reserve(scene->meshes.count);

    std::vector<std::uint32_t> tri_indices;
    for (std::size_t mi = 0; mi < scene->meshes.count; ++mi) {
        const ufbx_mesh* src_mesh = scene->meshes.data[mi];
        if (!src_mesh || src_mesh->num_faces == 0 || !src_mesh->vertex_position.exists) continue;

        vulchovy::render::MeshData mesh_data;
        ImportedMesh entry;

        const bool has_normals  = src_mesh->vertex_normal.exists;
        const bool has_uvs      = src_mesh->vertex_uv.exists;
        const bool has_tangents = src_mesh->vertex_tangent.exists;
        const bool has_bitan    = src_mesh->vertex_bitangent.exists;

        const std::size_t max_tri_verts = src_mesh->max_face_triangles * 3u;
        if (tri_indices.size() < max_tri_verts) {
            tri_indices.resize(max_tri_verts);
        }

        auto append_part = [&](const std::uint32_t* face_list, std::size_t face_count, std::uint32_t mat_index) {
            if (face_count == 0) return;
            const std::size_t base_vtx     = mesh_data.vertices_.size();
            const std::size_t index_offset = mesh_data.indices_.size();

            for (std::size_t fi = 0; fi < face_count; ++fi) {
                const ufbx_face face = src_mesh->faces.data[face_list ? face_list[fi] : fi];
                const std::uint32_t num_tris = ufbx_triangulate_face(
                    tri_indices.data(), tri_indices.size(), src_mesh, face);

                for (std::uint32_t ti = 0; ti < num_tris * 3u; ++ti) {
                    const std::uint32_t corner = tri_indices[ti];
                    vulchovy::render::Vertex v{};
                    v.position = to_vec3(ufbx_get_vertex_vec3(&src_mesh->vertex_position, corner));
                    if (has_normals) {
                        v.normal = to_vec3(ufbx_get_vertex_vec3(&src_mesh->vertex_normal, corner));
                        const float nlen = glm::length(v.normal);
                        v.normal = nlen > 1e-6f ? (v.normal / nlen) : glm::vec3{ 0.0f, 1.0f, 0.0f };
                    }
                    if (has_uvs) {
                        const glm::vec2 uv = to_vec2(ufbx_get_vertex_vec2(&src_mesh->vertex_uv, corner));
                        // FBX UV origin is bottom-left; flip V to match top-left image decoding.
                        v.uv = glm::vec2{ uv.x, 1.0f - uv.y };
                    }
                    if (has_tangents) {
                        glm::vec3 t = to_vec3(ufbx_get_vertex_vec3(&src_mesh->vertex_tangent, corner));
                        const float tlen = glm::length(t);
                        t = tlen > 1e-6f ? (t / tlen) : glm::vec3{ 1.0f, 0.0f, 0.0f };
                        float handedness = 1.0f;
                        if (has_bitan) {
                            const glm::vec3 b = to_vec3(ufbx_get_vertex_vec3(&src_mesh->vertex_bitangent, corner));
                            if (glm::dot(glm::cross(v.normal, t), b) < 0.0f) {
                                handedness = -1.0f;
                            }
                        }
                        v.tangent = glm::vec4{ t, handedness };
                    }
                    mesh_data.indices_.push_back(static_cast<std::uint32_t>(mesh_data.vertices_.size()));
                    mesh_data.vertices_.push_back(v);
                }
            }

            const std::size_t index_count = mesh_data.indices_.size() - index_offset;
            if (index_count == 0) return;

            if (!has_normals) {
                generate_missing_normals(mesh_data.vertices_, base_vtx, mesh_data.indices_, index_offset, index_count);
            }
            if (!has_tangents) {
                generate_missing_tangents(mesh_data.vertices_, base_vtx, mesh_data.indices_, index_offset, index_count);
            }

            const std::uint32_t slot = static_cast<std::uint32_t>(entry.part_material_indices.size());
            entry.part_material_indices.push_back(mat_index);
            mesh_data.submeshes_.push_back(vulchovy::render::SubMesh{
                .index_offset_  = static_cast<std::uint32_t>(index_offset),
                .index_count_   = static_cast<std::uint32_t>(index_count),
                .material_slot_ = slot,
            });
        };

        if (src_mesh->material_parts.count > 0) {
            for (std::size_t pi = 0; pi < src_mesh->material_parts.count; ++pi) {
                const ufbx_mesh_part& part = src_mesh->material_parts.data[pi];
                append_part(part.face_indices.data, part.face_indices.count, part.index);
            }
        } else {
            append_part(nullptr, src_mesh->num_faces, 0u);
        }

        if (mesh_data.vertices_.empty() || mesh_data.indices_.empty()) continue;

        compute_mesh_bounds(mesh_data);
        const std::string sub_key = "mesh_" + std::to_string(mi);
        const auto uuid           = sub_asset_id(metadata, sub_key, vulcal::asset::AssetType::Mesh);
        entry.mesh_id             = vulcal::asset::MeshAssetID{ uuid };
        vulcal::asset::MeshAsset::write(library.mesh_path(entry.mesh_id), mesh_data);
        imported_meshes.emplace(src_mesh, std::move(entry));
    }

    // 3. Build Prefab scene hierarchy from ufbx_scene::root_node
    vulcal::scene::Scene prefab_scene;

    auto resolve_node_materials = [&](const ufbx_node* node, const ImportedMesh& entry) {
        std::vector<vulcal::asset::MaterialAssetID> slots;
        slots.reserve(entry.part_material_indices.size());
        for (const std::uint32_t mat_idx : entry.part_material_indices) {
            const ufbx_material* mat_ptr = nullptr;
            if (node->materials.count > mat_idx) {
                mat_ptr = node->materials.data[mat_idx];
            } else if (node->mesh && node->mesh->materials.count > mat_idx) {
                mat_ptr = node->mesh->materials.data[mat_idx];
            }
            if (mat_ptr) {
                if (const auto it = material_ids.find(mat_ptr); it != material_ids.end()) {
                    slots.push_back(it->second);
                    continue;
                }
            }
            slots.push_back(ensure_default_material());
        }
        return slots;
    };

    auto build_node = [&](auto& self, const ufbx_node* node, vulcal::scene::Entity parent) -> void {
        if (!node) return;
        std::string node_name = ufbx_str(node->name);
        if (node_name.empty()) {
            node_name = "Node_" + std::to_string(node->typed_id);
        }
        auto entity = prefab_scene.create_entity(node_name);
        if (parent.valid()) {
            prefab_scene.set_parent(entity, parent);
        }

        auto& tr        = entity.get_component<vulcal::scene::TransformComponent>();
        tr.translation_ = to_vec3(node->local_transform.translation);
        tr.rotation_    = to_quat(node->local_transform.rotation);
        tr.scale_       = to_vec3(node->local_transform.scale);

        if (node->mesh) {
            if (const auto it = imported_meshes.find(node->mesh); it != imported_meshes.end()) {
                vulcal::scene::Entity mesh_target = entity;
                if (node->has_geometry_transform) {
                    mesh_target = prefab_scene.create_entity(node_name + "_Geometry");
                    prefab_scene.set_parent(mesh_target, entity);
                    auto& gtr        = mesh_target.get_component<vulcal::scene::TransformComponent>();
                    gtr.translation_ = to_vec3(node->geometry_transform.translation);
                    gtr.rotation_    = to_quat(node->geometry_transform.rotation);
                    gtr.scale_       = to_vec3(node->geometry_transform.scale);
                }
                auto& mr              = mesh_target.add_component<vulcal::scene::MeshRendererComponent>();
                mr.mesh_asset_id_     = it->second.mesh_id;
                auto mat_slots        = resolve_node_materials(node, it->second);
                if (!mat_slots.empty()) {
                    mr.material_asset_id_ = mat_slots[0];
                    mr.material_slots_    = std::move(mat_slots);
                }
            }
        }

        if (node->camera) {
            const ufbx_camera* src_cam = node->camera;
            auto& cam                  = entity.add_component<vulcal::scene::CameraComponent>();
            cam.primary_               = false;
            if (src_cam->projection_mode == UFBX_PROJECTION_MODE_ORTHOGRAPHIC) {
                cam.projection_type_     = vulcal::scene::CameraComponent::ProjectionType::Orthographic;
                const float half_w       = std::max(static_cast<float>(src_cam->orthographic_size.x) * 0.5f, 0.1f);
                const float half_h       = std::max(static_cast<float>(src_cam->orthographic_size.y) * 0.5f, 0.1f);
                cam.orthographic_left_   = -half_w;
                cam.orthographic_right_  = half_w;
                cam.orthographic_bottom_ = -half_h;
                cam.orthographic_top_    = half_h;
                cam.orthographic_near_   = std::max(static_cast<float>(src_cam->near_plane), 0.01f);
                cam.orthographic_far_    = std::max(static_cast<float>(src_cam->far_plane), cam.orthographic_near_ + 1.0f);
            } else {
                cam.projection_type_   = vulcal::scene::CameraComponent::ProjectionType::Perspective;
                cam.perspective_fov_y_ = glm::radians(std::clamp(static_cast<float>(src_cam->field_of_view_deg.y), 1.0f, 175.0f));
                cam.perspective_near_  = std::max(static_cast<float>(src_cam->near_plane), 0.01f);
                cam.perspective_far_   = std::max(static_cast<float>(src_cam->far_plane), cam.perspective_near_ + 1.0f);
            }
        }

        if (node->light) {
            const ufbx_light* src_light = node->light;
            if (src_light->type == UFBX_LIGHT_DIRECTIONAL || src_light->type == UFBX_LIGHT_POINT) {
                auto& light      = entity.add_component<vulcal::scene::LightComponent>();
                light.type_      = src_light->type == UFBX_LIGHT_DIRECTIONAL
                                       ? vulcal::scene::LightType::Directional
                                       : vulcal::scene::LightType::Point;
                light.color_     = to_vec3(src_light->color);
                light.intensity_ = std::max(static_cast<float>(src_light->intensity), 0.0f);
            }
        }

        for (std::size_t ci = 0; ci < node->children.count; ++ci) {
            self(self, node->children.data[ci], entity);
        }
    };

    if (!scene->root_node || scene->root_node->children.count == 0) {
        throw std::runtime_error("FBX file contains no scene nodes: " + source_file.string());
    }

    vulcal::scene::Entity root_parent;
    if (scene->root_node->children.count != 1) {
        root_parent = prefab_scene.create_entity(source_file.stem().string());
    }
    for (std::size_t ci = 0; ci < scene->root_node->children.count; ++ci) {
        build_node(build_node, scene->root_node->children.data[ci], root_parent);
    }

    const auto prefab_data = vulcal::asset::PrefabAsset::from_scene(prefab_scene);
    vulcal::asset::PrefabAsset::write(library.prefab_path(prefab_id), prefab_data);
    write_metadata(meta_path, metadata);

    base::log::info(
        "[asset][import][fbx] imported {} as prefab {} ({} meshes, {} materials, {} textures)",
        source_file.string(),
        prefab_id.to_string(),
        imported_meshes.size(),
        material_ids.size(),
        imported_textures.size()
    );
    return prefab_id;
}

} // namespace apps::asset_import
