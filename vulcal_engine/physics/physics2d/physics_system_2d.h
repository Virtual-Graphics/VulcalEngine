#pragma once

#include "physics/physics2d/physics_world_2d.h"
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

struct RaycastHit2D {
    bool hit = false;
    scene::Entity entity;
    glm::vec2 point{ 0.0f };
    glm::vec2 normal{ 0.0f };
    float distance = 0.0f;
    float fraction = 0.0f;
};

struct PhysicsCallbacks2D {
    std::function<void(scene::Entity, scene::Entity)> on_collision_enter;
    std::function<void(scene::Entity, scene::Entity)> on_collision_exit;
    std::function<void(scene::Entity, scene::Entity)> on_trigger_enter;
    std::function<void(scene::Entity, scene::Entity)> on_trigger_exit;
};

// Bridges ECS RigidBody2DComponent / Collider2DComponent with Box2D PhysicsWorld2D.
class PhysicsSystem2D {
public:
    PhysicsSystem2D()  = default;
    ~PhysicsSystem2D() = default;

    PhysicsSystem2D(const PhysicsSystem2D&)            = delete;
    PhysicsSystem2D& operator=(const PhysicsSystem2D&) = delete;

    void start(scene::Scene& scene);
    void update(scene::Scene& scene, float dt);
    void stop();

    bool is_running() const noexcept { return world_.has_value() && world_->is_valid(); }

    void set_callbacks(PhysicsCallbacks2D callbacks) { callbacks_ = std::move(callbacks); }

    void set_gravity(glm::vec2 gravity);
    glm::vec2 gravity() const;
    int body_count() const;

    bool has_body(scene::Entity entity) const;
    b2BodyId body_id(scene::Entity entity) const;

    void apply_force(scene::Entity entity, glm::vec2 force);
    void apply_impulse(scene::Entity entity, glm::vec2 impulse);
    glm::vec2 get_velocity(scene::Entity entity) const;
    void set_velocity(scene::Entity entity, glm::vec2 velocity);

    RaycastHit2D raycast(glm::vec2 origin, glm::vec2 direction, float max_distance) const;

    PhysicsWorld2D* world() noexcept { return world_ ? &*world_ : nullptr; }
    const PhysicsWorld2D* world() const noexcept { return world_ ? &*world_ : nullptr; }

private:
    void create_body_for_entity(scene::Scene& scene, entt::entity entity);
    void sync_entities(scene::Scene& scene);
    void sync_kinematic_targets(scene::Scene& scene, float step_dt);
    void sync_dynamic_transforms(scene::Scene& scene);
    void dispatch_events(scene::Scene& scene);

    static void* encode_entity(entt::entity entity) noexcept;
    static entt::entity decode_entity(void* user_data) noexcept;

    scene::Scene* scene_ = nullptr;
    std::optional<PhysicsWorld2D> world_;
    glm::vec2 default_gravity_{ 0.0f, -9.81f };
    std::unordered_map<entt::entity, b2BodyId> entity_bodies_;
    PhysicsCallbacks2D callbacks_;
};

} // namespace vulcal::physics
