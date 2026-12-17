#pragma once

#include <entt/entity/entity.hpp>

namespace vulcal::asset {
class GPUResourceRegistry;
}

namespace vulcal::scene {

class Scene;

struct SceneDebugDrawOptions {
    const asset::GPUResourceRegistry* gpu_resources = nullptr;
    entt::entity selected_entity                    = entt::null;
    float camera_aspect                             = 16.0f / 9.0f;
    bool colliders_3d                               = true;
    bool colliders_2d                               = true;
    bool mesh_aabbs                                 = false;
    bool lights                                     = true;
    bool cameras                                    = true;
    bool audio_sources                              = true;
    bool selected_axes                              = true;
    bool selected_only                              = false;
};

void draw_scene_debug(const Scene& scene, const SceneDebugDrawOptions& options = {});
void draw_colliders_3d(const Scene& scene, entt::entity filter_entity = entt::null);
void draw_colliders_2d(const Scene& scene, entt::entity filter_entity = entt::null);

} // namespace vulcal::scene
