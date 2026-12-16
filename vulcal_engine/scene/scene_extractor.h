#pragma once

#include "render/render_data.h"
#include "scene/components.h"

#include <glm/gtc/quaternion.hpp>
#include <cmath>
#include <optional>
#include <stdexcept>

namespace vulcal::asset {
class GPUResourceRegistry;
}

namespace vulcal::scene {

class Scene;

class SceneExtractor {
public:
    // Without a GPU resource registry, extracts camera, light, and environment data only.
    SceneExtractor() = default;
    explicit SceneExtractor(asset::GPUResourceRegistry& gpu_resources);

    enum class CameraPolicy { Primary, First };

    struct Options {
        CameraPolicy camera_policy_ = CameraPolicy::Primary;
        std::optional<vulchovy::render::CameraData> camera_override_;
        // Aspect ratio of the render target. Required when extracting a scene camera.
        float aspect_ = 0.0f;
    };

    vulchovy::render::RenderData extract(const Scene& scene, float aspect) const;
    vulchovy::render::RenderData extract(const Scene& scene, const Options& options) const;

private:
    asset::GPUResourceRegistry* gpu_resources_ = nullptr;

    static vulchovy::render::DirectionalLight make_directional_light(const LightComponent& light, const glm::quat& world_rotation) {
        const float len2 = glm::dot(world_rotation, world_rotation);
        const glm::quat q = len2 > 0.0f ? glm::normalize(world_rotation) : glm::quat{ 1.0f, 0.0f, 0.0f, 0.0f };
        return vulchovy::render::DirectionalLight{
            // Local -Z is the light's propagation direction. Position and scale do not affect it.
            .direction_ = glm::normalize(q * glm::vec3{ 0.0f, 0.0f, -1.0f }),
            .color_     = light.color_,
            .intensity_ = light.intensity_,
            .shadow_    = vulchovy::render::DirectionalLightShadow{
                                                                                    .enabled_     = light.shadow_enabled_,
                                                                                    .map_size_    = light.shadow_map_size_,
                                                                                    .center_      = light.shadow_center_,
                                                                                    .extent_      = light.shadow_extent_,
                                                                                    .near_        = light.shadow_near_,
                                                                                    .far_         = light.shadow_far_,
                                                                                    .depth_bias_  = light.shadow_depth_bias_,
                                                                                    .normal_bias_ = light.shadow_normal_bias_,
                                                                                    },
        };
    }

    static vulchovy::render::PointLight make_point_light(const LightComponent& light, const glm::mat4& world_transform) {
        return vulchovy::render::PointLight{
            .position_  = glm::vec3(world_transform[3]),
            .color_     = light.color_,
            .intensity_ = light.intensity_,
            .range_     = light.range_,
        };
    }

    vulchovy::render::Environment make_environment(const EnvironmentComponent& environment) const;

    static vulchovy::render::CameraData make_camera_data(const CameraComponent& camera, const glm::mat4& world_transform, float aspect) {
        if (camera.projection_type_ == CameraComponent::ProjectionType::Perspective) {
            const vulchovy::render::PerspectiveCamera::Spec spec{
                .fov_y_  = camera.perspective_fov_y_,
                .aspect_ = aspect,
                .near_   = camera.perspective_near_,
                .far_    = camera.perspective_far_,
            };
            return vulchovy::render::PerspectiveCamera{ spec }.data(world_transform);
        }

        const float height = camera.orthographic_top_ - camera.orthographic_bottom_;
        if (!std::isfinite(height) || height <= 0.0f) {
            throw std::invalid_argument("SceneExtractor: orthographic camera must have a positive finite height");
        }
        const float center = (camera.orthographic_left_ + camera.orthographic_right_) * 0.5f;
        const float width  = height * aspect;
        const float left   = center - width * 0.5f;
        const float right  = center + width * 0.5f;
        const float bottom = camera.orthographic_bottom_;
        const float top    = camera.orthographic_top_;

        const vulchovy::render::OrthographicCamera::Spec spec{
            .left_   = left,
            .right_  = right,
            .bottom_ = bottom,
            .top_    = top,
            .near_   = camera.orthographic_near_,
            .far_    = camera.orthographic_far_,
        };
        return vulchovy::render::OrthographicCamera{ spec }.data(world_transform);
    }
};

} // namespace vulcal::scene
