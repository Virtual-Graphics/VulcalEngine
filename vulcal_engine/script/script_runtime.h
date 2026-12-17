#pragma once

#include "scene/scene.h"
#include "script/runtime_services.h"
#include "script/script_backend.h"

#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace vulcal::audio {
class AudioSystem;
}
namespace vulcal::physics {
class PhysicsSystem2D;
class PhysicsSystem3D;
}
namespace vulcal::resource {
class ResourceProvider;
}

namespace vulcal::script {

class ScriptRuntime {
public:
    // The schema is shared by all scripts and must outlive the runtime.
    explicit ScriptRuntime(const scene::SceneSchema& schema = scene::scene_schema());
    ScriptRuntime(const scene::SceneSchema&&) = delete;
    ~ScriptRuntime();
    ScriptRuntime(const ScriptRuntime&)            = delete;
    ScriptRuntime& operator=(const ScriptRuntime&) = delete;

    void register_backend(std::unique_ptr<ScriptBackend> backend);
    void set_services(RuntimeServices services);
    const RuntimeServices& services() const noexcept { return services_; }

    void set_audio_system(audio::AudioSystem* audio) noexcept { services_.audio = audio; }
    void set_physics_system_2d(physics::PhysicsSystem2D* physics2d);
    void set_physics_system_3d(physics::PhysicsSystem3D* physics3d);

    void start(scene::Scene& scene, const std::filesystem::path& project_root);
    void start(scene::Scene& scene, const resource::ResourceProvider& resources);
    void start(scene::Scene& scene, std::shared_ptr<const resource::ResourceProvider> resources);
    void update(float delta_time);
    void stop();
    bool running() const { return scene_ != nullptr; }

    // Instantiates scripts for any entities that gained a ScriptComponent after start().
    void sync_new_scripts();

    void dispatch_collision_enter(scene::Entity a, scene::Entity b);
    void dispatch_collision_exit(scene::Entity a, scene::Entity b);
    void dispatch_trigger_enter(scene::Entity a, scene::Entity b);
    void dispatch_trigger_exit(scene::Entity a, scene::Entity b);

private:
    struct Entry {
        scene::Entity entity;
        std::unique_ptr<ScriptInstance> instance;
        std::string entity_id;
        std::string script_path;
        bool active = true;
    };

    void attach_script(scene::Entity entity, const scene::ScriptComponent& component);

    const scene::SceneSchema& schema_;
    std::unordered_map<std::string, std::unique_ptr<ScriptBackend>> backends_;
    std::vector<Entry> entries_;
    std::unordered_set<entt::entity> attached_entities_;
    scene::Scene* scene_ = nullptr;
    RuntimeServices services_;
    std::shared_ptr<const resource::ResourceProvider> owned_resources_;
    const resource::ResourceProvider* resources_ = nullptr;
};

} // namespace vulcal::script
