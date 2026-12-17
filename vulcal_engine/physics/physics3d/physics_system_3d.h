#pragma once

#include "physics/physics3d/physics_world_3d.h"
#include "scene/entity.h"

#include <entt/entt.hpp>
#include <functional>
#include <glm/glm.hpp>
#include <optional>
#include <unordered_map>

namespace vulcal::scene {
class Scene;
}

namespace vulcal::physics {

struct RaycastHit3D {
    bool hit = false;
    scene::Entity entity;
    glm::vec3 point{ 0.0f };
    glm::vec3 normal{ 0.0f };
    float distance = 0.0f;
    float fraction = 0.0f;
};

struct PhysicsCallbacks3D {
    std::function<void(scene::Entity, scene::Entity)> on_collision_enter;
    std::function<void(scene::Entity, scene::Entity)> on_collision_exit;
    std::function<void(scene::Entity, scene::Entity)> on_trigger_enter;
    std::function<void(scene::Entity, scene::Entity)> on_trigger_exit;
};

// Bridges ECS RigidBody3DComponent / Collider3DComponent with Box3D PhysicsWorld3D.
class PhysicsSystem3D {
public:
    PhysicsSystem3D()  = default;
    ~PhysicsSystem3D() = default;

    PhysicsSystem3D(const PhysicsSystem3D&)            = delete;
    PhysicsSystem3D& operator=(const PhysicsSystem3D&) = delete;

    void start(scene::Scene& scene);
    void update(scene::Scene& scene, float dt);
    void stop();

    bool is_running() const noexcept { return world_.has_value() && world_->is_valid(); }

    void set_callbacks(PhysicsCallbacks3D callbacks) { callbacks_ = std::move(callbacks); }

    void set_gravity(glm::vec3 gravity);
    glm::vec3 gravity() const;
    int body_count() const;

    bool has_body(scene::Entity entity) const;
    b3BodyId body_id(scene::Entity entity) const;

    void apply_force(scene::Entity entity, glm::vec3 force);
    void apply_impulse(scene::Entity entity, glm::vec3 impulse);
    glm::vec3 get_velocity(scene::Entity entity) const;
    void set_velocity(scene::Entity entity, glm::vec3 velocity);

    RaycastHit3D raycast(glm::vec3 origin, glm::vec3 direction, float max_distance) const;

    PhysicsWorld3D* world() noexcept { return world_ ? &*world_ : nullptr; }
    const PhysicsWorld3D* world() const noexcept { return world_ ? &*world_ : nullptr; }

private:
    void create_body_for_entity(scene::Scene& scene, entt::entity entity);
    void sync_entities(scene::Scene& scene);
    void sync_kinematic_targets(scene::Scene& scene, float step_dt);
    void sync_dynamic_transforms(scene::Scene& scene);
    void dispatch_events(scene::Scene& scene);

    static void* encode_entity(entt::entity entity) noexcept;
    static entt::entity decode_entity(void* user_data) noexcept;

    scene::Scene* scene_ = nullptr;
    std::optional<PhysicsWorld3D> world_;
    glm::vec3 default_gravity_{ 0.0f, -9.81f, 0.0f };
    std::unordered_map<entt::entity, b3BodyId> entity_bodies_;
    PhysicsCallbacks3D callbacks_;
};

} // namespace vulcal::physics
