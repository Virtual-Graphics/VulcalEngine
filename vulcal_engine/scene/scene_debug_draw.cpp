#include "scene/scene_debug_draw.h"

#include "asset/gpu_resource_registry.h"
#include "base/math.h"
#include "render/debug_draw.h"
#include "scene/components.h"
#include "scene/scene.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

namespace vulcal::scene {
namespace {

constexpr float kMinExtent = 0.01f;

bool should_draw(entt::entity entity, entt::entity filter_entity) {
    return filter_entity == entt::null || entity == filter_entity;
}

void draw_mesh_aabbs(const Scene& scene, const asset::GPUResourceRegistry& gpu_resources, entt::entity filter_entity) {
    constexpr glm::vec4 kAabbColor{ 1.0f, 0.8f, 0.2f, 1.0f };
    const auto& registry = scene.registry();

    for (auto entity: registry.view<MeshRendererComponent>()) {
        if (!should_draw(entity, filter_entity)) continue;
        const auto& renderer = registry.get<MeshRendererComponent>(entity);
        if (!renderer.visible_ || renderer.mesh_asset_id_.is_nil()) continue;

        const auto* mesh = gpu_resources.find_mesh_data(renderer.mesh_asset_id_);
        if (!mesh) continue;

        const glm::mat4 world_mat = scene.world_transform(entity);
        const glm::vec3 bmin      = mesh->bounds_min_;
        const glm::vec3 bmax      = mesh->bounds_max_;

        glm::vec3 world_min(std::numeric_limits<float>::max());
        glm::vec3 world_max(std::numeric_limits<float>::lowest());
        for (int i = 0; i < 8; ++i) {
            const glm::vec3 corner{
                (i & 1) ? bmax.x : bmin.x,
                (i & 2) ? bmax.y : bmin.y,
                (i & 4) ? bmax.z : bmin.z,
            };
            const glm::vec3 transformed = glm::vec3(world_mat * glm::vec4(corner, 1.0f));
            world_min                   = glm::min(world_min, transformed);
            world_max                   = glm::max(world_max, transformed);
        }
        vulchovy::render::DebugDraw::draw_aabb(world_min, world_max, kAabbColor);
    }
}

void draw_lights(const Scene& scene, entt::entity filter_entity) {
    const auto& registry = scene.registry();
    for (auto entity: registry.view<LightComponent>()) {
        if (!should_draw(entity, filter_entity)) continue;
        const auto& light         = registry.get<LightComponent>(entity);
        const glm::mat4 world_mat = scene.world_transform(entity);
        const auto trs            = base::math::decompose_trs(world_mat).value_or(base::math::TRS{});
        const glm::vec3 pos       = trs.translation_;
        const glm::quat rot       = base::math::safe_normalize(trs.rotation_);
        const glm::vec4 color     = glm::vec4(glm::clamp(light.color_, glm::vec3(0.2f), glm::vec3(1.0f)), 1.0f);

        if (light.type_ == LightType::Directional) {
            const glm::vec3 dir = glm::normalize(rot * glm::vec3{ 0.0f, 0.0f, -1.0f });
            vulchovy::render::DebugDraw::draw_sphere(pos, 0.25f, color, true, 16);
            vulchovy::render::DebugDraw::draw_arrow(pos, pos + dir * 2.5f, color, true, 0.35f);
        } else {
            vulchovy::render::DebugDraw::draw_sphere(pos, 0.15f, color, true, 12);
            vulchovy::render::DebugDraw::draw_sphere(pos, std::max(light.range_, 0.05f), color * glm::vec4(1.0f, 1.0f, 1.0f, 0.7f));
        }
    }
}

void draw_cameras(const Scene& scene, float aspect, entt::entity filter_entity) {
    constexpr glm::vec4 kCameraColor{ 0.85f, 0.85f, 1.0f, 0.95f };
    const float safe_aspect = aspect > 0.01f ? aspect : (16.0f / 9.0f);
    const auto& registry    = scene.registry();

    for (auto entity: registry.view<CameraComponent>()) {
        if (!should_draw(entity, filter_entity)) continue;
        const auto& cam           = registry.get<CameraComponent>(entity);
        const glm::mat4 world_mat = scene.world_transform(entity);
        const glm::mat4 view      = glm::inverse(world_mat);

        glm::mat4 proj{ 1.0f };
        if (cam.projection_type_ == CameraComponent::ProjectionType::Perspective) {
            const float near_p = std::max(cam.perspective_near_, 0.01f);
            const float far_p  = std::max(cam.perspective_far_, near_p + 0.01f);
            proj               = glm::perspective(cam.perspective_fov_y_, safe_aspect, near_p, far_p);
        } else {
            const float height = std::max(cam.orthographic_top_ - cam.orthographic_bottom_, 0.01f);
            const float center = (cam.orthographic_left_ + cam.orthographic_right_) * 0.5f;
            const float width  = height * safe_aspect;
            proj               = glm::ortho(center - width * 0.5f, center + width * 0.5f,
                                            cam.orthographic_bottom_, cam.orthographic_top_,
                                            cam.orthographic_near_, cam.orthographic_far_);
        }
        vulchovy::render::DebugDraw::draw_frustum(proj * view, kCameraColor);
    }
}

void draw_audio_sources(const Scene& scene, entt::entity filter_entity) {
    constexpr glm::vec4 kMinDistColor{ 0.25f, 0.9f, 0.85f, 0.9f };
    constexpr glm::vec4 kMaxDistColor{ 0.35f, 0.55f, 0.85f, 0.55f };
    const auto& registry = scene.registry();

    for (auto entity: registry.view<AudioSourceComponent>()) {
        if (!should_draw(entity, filter_entity)) continue;
        const auto& src = registry.get<AudioSourceComponent>(entity);
        if (!src.spatial_) continue;

        const glm::mat4 world_mat = scene.world_transform(entity);
        const glm::vec3 pos       = glm::vec3(world_mat[3]);
        if (src.min_distance_ > 0.0f) {
            vulchovy::render::DebugDraw::draw_sphere(pos, src.min_distance_, kMinDistColor, true, 20);
        }
        if (src.max_distance_ > src.min_distance_) {
            vulchovy::render::DebugDraw::draw_sphere(pos, src.max_distance_, kMaxDistColor, true, 24);
        }
    }
}

} // namespace

void draw_scene_debug(const Scene& scene, const SceneDebugDrawOptions& options) {
    const entt::entity filter = options.selected_only ? options.selected_entity : entt::null;
    if (options.selected_only && filter == entt::null) return;

    if (options.colliders_3d) {
        draw_colliders_3d(scene, filter);
    }
    if (options.colliders_2d) {
        draw_colliders_2d(scene, filter);
    }
    if (options.mesh_aabbs && options.gpu_resources) {
        draw_mesh_aabbs(scene, *options.gpu_resources, filter);
    }
    if (options.lights) {
        draw_lights(scene, filter);
    }
    if (options.cameras) {
        draw_cameras(scene, options.camera_aspect, filter);
    }
    if (options.audio_sources) {
        draw_audio_sources(scene, filter);
    }
    if (options.selected_axes && options.selected_entity != entt::null &&
        scene.registry().valid(options.selected_entity)) {
        const glm::mat4 world_mat = scene.world_transform(options.selected_entity);
        vulchovy::render::DebugDraw::draw_axes(glm::vec3(world_mat[3]), 0.75f, false);
    }
}

void draw_colliders_3d(const Scene& scene, entt::entity filter_entity) {
    const auto& registry = scene.registry();
    for (auto entity: registry.view<Collider3DComponent>()) {
        if (!should_draw(entity, filter_entity)) continue;
        const auto& collider      = registry.get<Collider3DComponent>(entity);
        const glm::mat4 world_mat = scene.world_transform(entity);
        const auto trs            = base::math::decompose_trs(world_mat).value_or(base::math::TRS{});

        const glm::vec3 pos       = trs.translation_;
        const glm::quat rot       = base::math::safe_normalize(trs.rotation_);
        const glm::vec3 abs_scale = glm::max(glm::abs(trs.scale_), glm::vec3(kMinExtent));
        const glm::vec3 center    = pos + rot * (collider.offset_ * trs.scale_);
        const glm::vec4 color     = collider.is_trigger_
                                            ? glm::vec4{ 0.2f, 0.85f, 1.0f, 1.0f }
                                            : glm::vec4{ 0.2f, 0.95f, 0.3f, 1.0f };

        switch (collider.shape_) {
            case Collider3DShape::Box: {
                const glm::vec3 half = glm::max(collider.half_extents_ * abs_scale, glm::vec3(kMinExtent));
                vulchovy::render::DebugDraw::draw_obb(center, rot, half, color);
                break;
            }
            case Collider3DShape::Sphere: {
                const float r = std::max(collider.radius_ * std::max({ abs_scale.x, abs_scale.y, abs_scale.z }), kMinExtent);
                vulchovy::render::DebugDraw::draw_sphere(center, r, color);
                break;
            }
            case Collider3DShape::Capsule: {
                const float r       = std::max(collider.radius_ * std::max(abs_scale.x, abs_scale.z), kMinExtent);
                const float total_h = std::max(collider.height_ * abs_scale.y, r * 2.0f);
                vulchovy::render::DebugDraw::draw_capsule(center, rot, r, total_h, color);
                break;
            }
        }
    }
}

void draw_colliders_2d(const Scene& scene, entt::entity filter_entity) {
    constexpr int kSegments = 24;
    const auto& registry    = scene.registry();
    for (auto entity: registry.view<Collider2DComponent>()) {
        if (!should_draw(entity, filter_entity)) continue;
        const auto& collider      = registry.get<Collider2DComponent>(entity);
        const glm::mat4 world_mat = scene.world_transform(entity);
        const auto trs            = base::math::decompose_trs(world_mat).value_or(base::math::TRS{});

        const glm::quat n         = base::math::safe_normalize(trs.rotation_);
        const float z_angle       = std::atan2(2.0f * (n.w * n.z + n.x * n.y), 1.0f - 2.0f * (n.y * n.y + n.z * n.z));
        const glm::quat rot       = glm::angleAxis(z_angle, glm::vec3{ 0.0f, 0.0f, 1.0f });
        const glm::vec2 abs_scale = glm::max(glm::abs(glm::vec2{ trs.scale_.x, trs.scale_.y }), glm::vec2(kMinExtent));
        const glm::vec3 center    = trs.translation_ + rot * glm::vec3{ collider.offset_.x * trs.scale_.x, collider.offset_.y * trs.scale_.y, 0.0f };
        const glm::vec4 color     = collider.is_trigger_
                                            ? glm::vec4{ 0.2f, 0.85f, 1.0f, 1.0f }
                                            : glm::vec4{ 0.2f, 0.95f, 0.3f, 1.0f };

        auto to_world = [&](const glm::vec2& local) { return center + rot * glm::vec3{ local.x, local.y, 0.0f }; };

        switch (collider.shape_) {
            case Collider2DShape::Box: {
                const glm::vec2 h     = glm::max(collider.half_extents_ * abs_scale, glm::vec2(kMinExtent));
                const glm::vec3 c[4]  = {
                    to_world({ -h.x, -h.y }), to_world({  h.x, -h.y }),
                    to_world({  h.x,  h.y }), to_world({ -h.x,  h.y }),
                };
                for (int i = 0; i < 4; ++i) {
                    vulchovy::render::DebugDraw::draw_line(c[i], c[(i + 1) % 4], color);
                }
                break;
            }
            case Collider2DShape::Circle: {
                const float r = std::max(collider.radius_ * std::max(abs_scale.x, abs_scale.y), kMinExtent);
                vulchovy::render::DebugDraw::draw_circle(center, { 0.0f, 0.0f, 1.0f }, r, color, true, kSegments);
                break;
            }
            case Collider2DShape::Capsule: {
                const float r        = std::max(collider.radius_ * abs_scale.x, kMinExtent);
                const float total_h  = std::max(collider.height_ * abs_scale.y, r * 2.0f);
                const float half_seg = std::max(0.0f, total_h * 0.5f - r);

                vulchovy::render::DebugDraw::draw_line(to_world({ -r, -half_seg }), to_world({ -r, half_seg }), color);
                vulchovy::render::DebugDraw::draw_line(to_world({  r, -half_seg }), to_world({  r, half_seg }), color);

                constexpr int kHalfSegs = kSegments / 2;
                constexpr float kPi     = glm::pi<float>();
                for (int i = 0; i < kHalfSegs; ++i) {
                    const float a0 = kPi * static_cast<float>(i) / static_cast<float>(kHalfSegs);
                    const float a1 = kPi * static_cast<float>(i + 1) / static_cast<float>(kHalfSegs);
                    vulchovy::render::DebugDraw::draw_line(
                        to_world({ std::cos(a0) * r,  half_seg + std::sin(a0) * r }),
                        to_world({ std::cos(a1) * r,  half_seg + std::sin(a1) * r }), color);
                    vulchovy::render::DebugDraw::draw_line(
                        to_world({ std::cos(a0) * r, -half_seg - std::sin(a0) * r }),
                        to_world({ std::cos(a1) * r, -half_seg - std::sin(a1) * r }), color);
                }
                break;
            }
        }
    }
}

} // namespace vulcal::scene
