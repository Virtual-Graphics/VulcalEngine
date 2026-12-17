#pragma once

#include "scene/entity.h"

#include <filesystem>
#include <memory>
#include <string_view>

namespace vulcal::audio {
class AudioSystem;
}
namespace vulcal::physics {
class PhysicsSystem2D;
class PhysicsSystem3D;
}
namespace vulcal::scene {
class Scene;
class SceneSchema;
}

namespace vulcal::script {

struct ScriptContext {
    scene::Scene& scene;
    scene::Entity entity;
    const scene::SceneSchema& schema;
    audio::AudioSystem* audio           = nullptr;
    physics::PhysicsSystem2D* physics2d = nullptr;
    physics::PhysicsSystem3D* physics3d = nullptr;
};

class ScriptInstance {
public:
    virtual ~ScriptInstance()                          = default;
    virtual void on_create()                           = 0;
    virtual void on_update(float delta_time)           = 0;
    virtual void on_destroy()                          = 0;
    virtual void on_collision_enter(scene::Entity /*other*/) {}
    virtual void on_collision_exit(scene::Entity /*other*/) {}
    virtual void on_trigger_enter(scene::Entity /*other*/) {}
    virtual void on_trigger_exit(scene::Entity /*other*/) {}
};

class ScriptBackend {
public:
    virtual ~ScriptBackend()                                    = default;
    virtual std::string_view extension() const                  = 0;
    virtual std::unique_ptr<ScriptInstance> create(const ScriptContext& context,
            const std::filesystem::path& script_path) = 0;
    virtual std::unique_ptr<ScriptInstance> create_source(const ScriptContext& context, std::string_view source,
                                                           std::string_view source_name) {
        (void)source;
        return create(context, std::filesystem::path{ source_name });
    }
};

} // namespace vulcal::script
