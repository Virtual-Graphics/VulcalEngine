#include "scene/scene_extractor.h"

#include "base/profiler.h"

#include "asset/gpu_resource_registry.h"
#include "base/logger.h"
#include "base/math.h"
#include "scene/components.h"
#include "scene/scene.h"

#include <cmath>
#include <stdexcept>
#include <unordered_map>

namespace vulcal::scene {
namespace {

struct WorldTransform {
    glm::mat4 matrix_{ 1.0f };
    glm::quat rotation_{ 1.0f, 0.0f, 0.0f, 0.0f };
};

using WorldTransformMap = std::unordered_map<entt::entity, WorldTransform>;

void compute_subtree_transforms(const entt::registry& registry, entt::entity handle, const WorldTransform& parent_world,
                                WorldTransformMap& out) {
    if (!registry.valid(handle)) return;
    const auto* transform = registry.try_get<TransformComponent>(handle);
    const WorldTransform world = transform
        ? WorldTransform{
              .matrix_   = parent_world.matrix_ * transform->matrix(),
              .rotation_ = glm::normalize(parent_world.rotation_ * base::math::safe_normalize(transform->rotation_)),
          }
        : parent_world;
    out.emplace(handle, world);

    if (const auto* hierarchy = registry.try_get<HierarchyComponent>(handle)) {
        for (const auto child: hierarchy->children_) {
            compute_subtree_transforms(registry, child, world, out);
        }
    }
}

WorldTransformMap compute_world_transforms(const Scene& scene) {
    WorldTransformMap out;
    const auto& registry = scene.registry();
    const auto view      = registry.view<const HierarchyComponent>();
    out.reserve(view.size());
    for (const auto entity: view) {
        if (view.get<const HierarchyComponent>(entity).parent_ == entt::null) {
            compute_subtree_transforms(registry, entity, WorldTransform{}, out);
        }
    }
    return out;
}

WorldTransform lookup_world_transform(const WorldTransformMap& world_transforms, entt::entity entity,
                                      const TransformComponent& fallback) {
    if (const auto it = world_transforms.find(entity); it != world_transforms.end()) {
        return it->second;
    }
    return WorldTransform{ .matrix_ = fallback.matrix(), .rotation_ = base::math::safe_normalize(fallback.rotation_) };
}

struct CameraSelection {
    const CameraComponent* camera_ = nullptr;
    glm::mat4 world_transform_{ 1.0f };
};

CameraSelection find_camera(const Scene& scene, const WorldTransformMap& world_transforms,
                            SceneExtractor::CameraPolicy policy) {
    const auto view = scene.registry().view<const TransformComponent, const CameraComponent>();
    CameraSelection result;

    for (const auto entity: view) {
        const auto& camera    = view.get<const CameraComponent>(entity);
        const auto& transform = view.get<const TransformComponent>(entity);
        const auto world      = lookup_world_transform(world_transforms, entity, transform).matrix_;

        if (result.camera_ == nullptr) {
            result.camera_          = &camera;
            result.world_transform_ = world;
        }

        if (policy == SceneExtractor::CameraPolicy::Primary && camera.primary_) {
            return CameraSelection{ &camera, world };
        }
    }

    return result;
}

} // namespace

SceneExtractor::SceneExtractor(asset::GPUResourceRegistry& gpu_resources) : gpu_resources_(&gpu_resources) {}

vulchovy::render::Environment SceneExtractor::make_environment(const EnvironmentComponent& environment) const {
    vulchovy::render::TextureHandle skybox{};
    if (!environment.skybox_texture_.is_nil() && gpu_resources_) {
        skybox = gpu_resources_->resolve(environment.skybox_texture_);
    }
    return vulchovy::render::Environment{
        .ambient_color_   = environment.ambient_color_,
        .clear_color_     = environment.clear_color_,
        .skybox_          = skybox,
        .skybox_enabled_  = environment.skybox_enabled_,
        .hdr_enabled_     = environment.hdr_enabled_,
        .bloom_enabled_   = environment.bloom_enabled_,
        .bloom_threshold_ = environment.bloom_threshold_,
        .bloom_intensity_ = environment.bloom_intensity_,
        .exposure_        = environment.exposure_,
        .ibl_intensity_   = environment.ibl_intensity_,
        .anti_aliasing_   = [&] {
            switch (environment.anti_aliasing_) {
                case AntiAliasingMode::None: return vulchovy::render::AntiAliasingMode::None;
                case AntiAliasingMode::FXAA: return vulchovy::render::AntiAliasingMode::FXAA;
                case AntiAliasingMode::TAA:  return vulchovy::render::AntiAliasingMode::TAA;
            }
            return vulchovy::render::AntiAliasingMode::FXAA;
        }(),
        .ao_enabled_      = environment.ao_enabled_,
        .ao_radius_       = environment.ao_radius_,
        .ao_intensity_    = environment.ao_intensity_,
        .cas_enabled_     = environment.cas_enabled_,
        .cas_sharpness_   = environment.cas_sharpness_,
    };
}

vulchovy::render::RenderData SceneExtractor::extract(const Scene& scene, float aspect) const {
    Options options;
    options.aspect_ = aspect;
    return extract(scene, options);
}

vulchovy::render::RenderData SceneExtractor::extract(const Scene& scene, const Options& options) const {
    VULCAL_PROFILE_SCOPE();
    VULCAL_PROFILE_PLOT("Scene/Entities", scene.registry().view<const IDComponent>().size());
    vulchovy::render::RenderData data;
    const auto world_transforms = compute_world_transforms(scene);

    if (options.camera_override_) {
        data.camera_ = *options.camera_override_;
    } else {
        if (!std::isfinite(options.aspect_) || options.aspect_ <= 0.0f) {
            throw std::invalid_argument("SceneExtractor: camera aspect must be positive and finite");
        }
        const auto camera = find_camera(scene, world_transforms, options.camera_policy_);
        if (camera.camera_ == nullptr) {
            base::log::error("[scene] scene has no camera");
            throw std::runtime_error("SceneExtractor: scene has no camera");
        }
        data.camera_ = make_camera_data(*camera.camera_, camera.world_transform_, options.aspect_);
    }

    const auto environment_view = scene.registry().view<const EnvironmentComponent>();
    if (!environment_view.empty()) {
        data.environment_ = make_environment(environment_view.get<const EnvironmentComponent>(environment_view.front()));
    }

    const auto light_view = scene.registry().view<const TransformComponent, const LightComponent>();
    for (const auto entity: light_view) {
        const auto& light     = light_view.get<const LightComponent>(entity);
        const auto& transform = light_view.get<const TransformComponent>(entity);
        const auto world      = lookup_world_transform(world_transforms, entity, transform);
        switch (light.type_) {
            case LightType::Directional:
                if (!data.directional_light_) {
                    data.directional_light_ = make_directional_light(light, world.rotation_);
                }
                break;
            case LightType::Point:
                data.point_lights_.push_back(make_point_light(light, world.matrix_));
                break;
        }
    }

    const auto render_view = scene.registry().view<const TransformComponent, const MeshRendererComponent>();
    for (const auto entity: render_view) {
        const auto& transform = render_view.get<const TransformComponent>(entity);
        const auto& renderer  = render_view.get<const MeshRendererComponent>(entity);
        if (!renderer.visible_ || renderer.mesh_asset_id_.is_nil() || !gpu_resources_) {
            continue;
        }

        const auto mesh = gpu_resources_->resolve(renderer.mesh_asset_id_);
        if (mesh.value_ == 0) continue;

        std::vector<vulchovy::render::MaterialHandle> materials;
        if (!renderer.material_slots_.empty()) {
            materials.reserve(renderer.material_slots_.size());
            bool all_valid = true;
            for (const auto& mat_id: renderer.material_slots_) {
                const auto handle = gpu_resources_->resolve(mat_id);
                if (handle.value_ == 0) {
                    all_valid = false;
                    break;
                }
                materials.push_back(handle);
            }
            if (!all_valid) continue;
        } else {
            const auto material = gpu_resources_->resolve(renderer.material_asset_id_);
            if (material.value_ == 0) continue;
            materials.push_back(material);
        }

        data.meshes_.push_back(vulchovy::render::MeshItem{
            .mesh_            = mesh,
            .materials_       = std::move(materials),
            .world_transform_ = lookup_world_transform(world_transforms, entity, transform).matrix_,
            .entity_id_       = entt::to_integral(entity) + 1u,
        });
    }

    const auto sprite_view = scene.registry().view<const TransformComponent, const SpriteRendererComponent>();
    for (const auto entity: sprite_view) {
        const auto& transform = sprite_view.get<const TransformComponent>(entity);
        const auto& sprite    = sprite_view.get<const SpriteRendererComponent>(entity);
        if (!sprite.visible_ || !gpu_resources_) {
            continue;
        }

        vulchovy::render::TextureHandle texture{};
        if (!sprite.texture_asset_id_.is_nil()) {
            texture = gpu_resources_->resolve(sprite.texture_asset_id_);
            if (texture.value_ == 0) continue;
        }

        data.sprites_.push_back(vulchovy::render::SpriteItem{
            .texture_         = texture,
            .color_           = sprite.color_,
            .uv_rect_         = sprite.uv_rect_,
            .pivot_           = sprite.pivot_,
            .flip_x_          = sprite.flip_x_,
            .flip_y_          = sprite.flip_y_,
            .sorting_order_   = sprite.sorting_order_,
            .world_transform_ = lookup_world_transform(world_transforms, entity, transform).matrix_,
            .entity_id_       = entt::to_integral(entity) + 1u,
        });
    }

    return data;
}

} // namespace vulcal::scene
