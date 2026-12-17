#pragma once

namespace vulcal::scene {

class Scene;

struct SceneDebugDrawOptions {
    bool colliders_3d = true;
};

void draw_scene_debug(const Scene& scene, const SceneDebugDrawOptions& options = {});
void draw_colliders_3d(const Scene& scene);

} // namespace vulcal::scene
