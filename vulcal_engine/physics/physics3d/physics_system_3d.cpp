#include "physics/physics3d/physics_system_3d.h"

#include "base/math.h"
#include "scene/components.h"
#include "scene/scene.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace vulcal::physics {
namespace {

constexpr float kMinColliderExtent = 0.01f;

b3BodyType to_b3_body_type(scene::RigidBody3DType type) noexcept {
    switch (type) {
        case scene::RigidBody3DType::Static:    return b3_staticBody;
        case scene::RigidBody3DType::Kinematic: return b3_kinematicBody;
        case scene::RigidBody3DType::Dynamic:   return b3_dynamicBody;
    }
    return b3_dynamicBody;
}

void attach_collider_shape(b3BodyId body_id, const scene::Collider3DComponent& collider, const glm::vec3& world_scale,
                           void* user_data) {
    const glm::vec3 abs_scale = glm::max(glm::abs(world_scale), glm::vec3(kMinColliderExtent));
    const b3Vec3 scaled_offset = to_b3_vec3(collider.offset_ * world_scale);

    b3ShapeDef shape_def                = b3DefaultShapeDef();
    shape_def.userData                  = user_data;
    shape_def.density                   = std::max(0.0f, collider.density_);
    shape_def.baseMaterial.friction     = std::clamp(collider.friction_, 0.0f, 1.0f);
    shape_def.baseMaterial.restitution  = std::clamp(collider.restitution_, 0.0f, 1.0f);
    shape_def.isSensor                  = collider.is_trigger_;
    // Enable sensor events on both sensors and non-sensors so Box3D emits sensor overlap events.
    shape_def.enableSensorEvents        = true;
    shape_def.enableContactEvents       = !collider.is_trigger_;

    switch (collider.shape_) {
        case scene::Collider3DShape::Box: {
            const glm::vec3 half = glm::max(collider.half_extents_ * abs_scale, glm::vec3(kMinColliderExtent));
            const b3BoxHull box  = b3MakeOffsetBoxHull(half.x, half.y, half.z, scaled_offset);
            b3CreateHullShape(body_id, &shape_def, &box.base);
            break;
        }
        case scene::Collider3DShape::Sphere: {
            const float max_scale = std::max({ abs_scale.x, abs_scale.y, abs_scale.z });
            const float radius    = std::max(collider.radius_ * max_scale, kMinColliderExtent);
            const b3Sphere sphere = { scaled_offset, radius };
            b3CreateSphereShape(body_id, &shape_def, &sphere);
            break;
        }
        case scene::Collider3DShape::Capsule: {
            const float radius_scale = std::max(abs_scale.x, abs_scale.z);
            const float radius       = std::max(collider.radius_ * radius_scale, kMinColliderExtent);
            const float total_height = std::max(collider.height_ * abs_scale.y, radius * 2.0f);
            const float half_segment = std::max(0.0f, total_height * 0.5f - radius);
            const b3Capsule capsule  = {
                { scaled_offset.x, scaled_offset.y - half_segment, scaled_offset.z },
                { scaled_offset.x, scaled_offset.y + half_segment, scaled_offset.z },
                radius,
            };
            b3CreateCapsuleShape(body_id, &shape_def, &capsule);
            break;
        }
    }
}

} // namespace

void* PhysicsSystem3D::encode_entity(entt::entity entity) noexcept {
    // Shift by +1 so entity 0 never collides with nullptr.
    return reinterpret_cast<void*>(static_cast<std::uintptr_t>(entt::to_integral(entity)) + 1u);
}

entt::entity PhysicsSystem3D::decode_entity(void* user_data) noexcept {
    const auto raw = reinterpret_cast<std::uintptr_t>(user_data);
    if (raw == 0u) return entt::null;
    return static_cast<entt::entity>(static_cast<entt::id_type>(raw - 1u));
}

void PhysicsSystem3D::start(scene::Scene& scene) {
    stop();
    scene_ = &scene;
    world_.emplace(default_gravity_);
    sync_entities(scene);
}

void PhysicsSystem3D::stop() {
    entity_bodies_.clear();
    world_.reset();
    scene_ = nullptr;
}

void PhysicsSystem3D::create_body_for_entity(scene::Scene& scene, entt::entity entity) {
    if (!is_running() || entity_bodies_.contains(entity)) return;

    const auto& registry = scene.registry();
    const auto* rb       = registry.try_get<scene::RigidBody3DComponent>(entity);
    const auto* collider = registry.try_get<scene::Collider3DComponent>(entity);
    if (!rb && !collider) return;

    const glm::mat4 world_mat = scene.world_transform(entity);
    const auto trs            = base::math::decompose_trs(world_mat).value_or(base::math::TRS{});
    void* user_data           = encode_entity(entity);

    b3BodyDef body_def = b3DefaultBodyDef();
    // Entities with only Collider3DComponent default to Static so level geometry needs no RigidBody3DComponent.
    body_def.type     = rb ? to_b3_body_type(rb->type_) : b3_staticBody;
    body_def.position = to_b3_pos(trs.translation_);
    body_def.rotation = to_b3_quat(base::math::safe_normalize(trs.rotation_));
    body_def.userData = user_data;

    if (rb) {
        body_def.linearDamping  = std::max(0.0f, rb->linear_damping_);
        body_def.angularDamping = std::max(0.0f, rb->angular_damping_);
        body_def.gravityScale   = rb->gravity_scale_;
        body_def.fixedRotation  = rb->fixed_rotation_;
        body_def.isBullet       = rb->is_bullet_;
    }

    const b3BodyId body_id = b3CreateBody(world_->handle(), &body_def);
    if (!b3Body_IsValid(body_id)) return;

    if (collider) {
        attach_collider_shape(body_id, *collider, trs.scale_, user_data);
    }

    entity_bodies_.emplace(entity, body_id);
}

void PhysicsSystem3D::sync_entities(scene::Scene& scene) {
    if (!is_running()) return;
    auto& registry = scene.registry();

    // Remove bodies for entities that were destroyed or lost both physics components.
    for (auto it = entity_bodies_.begin(); it != entity_bodies_.end();) {
        const entt::entity entity = it->first;
        const bool keep = registry.valid(entity) &&
                          (registry.all_of<scene::RigidBody3DComponent>(entity) ||
                           registry.all_of<scene::Collider3DComponent>(entity));
        if (!keep) {
            if (b3Body_IsValid(it->second)) {
                b3DestroyBody(it->second);
            }
            it = entity_bodies_.erase(it);
        } else {
            ++it;
        }
    }

    // Create bodies for newly added entities with RigidBody3DComponent or Collider3DComponent.
    for (auto entity: registry.view<scene::RigidBody3DComponent>()) {
        if (!entity_bodies_.contains(entity)) {
            create_body_for_entity(scene, entity);
        }
    }
    for (auto entity: registry.view<scene::Collider3DComponent>()) {
        if (!entity_bodies_.contains(entity)) {
            create_body_for_entity(scene, entity);
        }
    }
}

void PhysicsSystem3D::sync_kinematic_targets(scene::Scene& scene, float step_dt) {
    if (!is_running() || step_dt <= 0.0f) return;
    auto& registry = scene.registry();

    for (const auto& [entity, body_id]: entity_bodies_) {
        if (!b3Body_IsValid(body_id) || b3Body_GetType(body_id) != b3_kinematicBody) continue;
        if (!registry.valid(entity)) continue;

        const glm::mat4 world_mat = scene.world_transform(entity);
        const auto trs            = base::math::decompose_trs(world_mat).value_or(base::math::TRS{});
        const b3WorldTransform target = {
            to_b3_pos(trs.translation_),
            to_b3_quat(base::math::safe_normalize(trs.rotation_)),
        };
        b3Body_SetTargetTransform(body_id, target, step_dt, true);
    }
}

void PhysicsSystem3D::sync_dynamic_transforms(scene::Scene& scene) {
    if (!is_running()) return;
    auto& registry = scene.registry();

    for (const auto& [entity, body_id]: entity_bodies_) {
        if (!b3Body_IsValid(body_id) || b3Body_GetType(body_id) != b3_dynamicBody) continue;
        if (!registry.valid(entity)) continue;

        auto* tc = registry.try_get<scene::TransformComponent>(entity);
        if (!tc) continue;

        const b3WorldTransform body_transform = b3Body_GetTransform(body_id);
        const glm::vec3 world_pos             = to_glm_pos(body_transform.p);
        const glm::quat world_rot             = base::math::safe_normalize(to_glm_quat(body_transform.q));

        const auto* hierarchy = registry.try_get<scene::HierarchyComponent>(entity);
        const entt::entity parent = (hierarchy && hierarchy->parent_ != entt::null && registry.valid(hierarchy->parent_))
                                            ? hierarchy->parent_
                                            : entt::null;
        if (parent != entt::null) {
            const glm::mat4 parent_world = scene.world_transform(parent);
            const auto parent_trs        = base::math::decompose_trs(parent_world).value_or(base::math::TRS{});
            const glm::mat4 inv_parent   = glm::inverse(parent_world);
            tc->translation_             = glm::vec3(inv_parent * glm::vec4(world_pos, 1.0f));
            tc->rotation_                = base::math::safe_normalize(glm::inverse(parent_trs.rotation_) * world_rot);
        } else {
            tc->translation_ = world_pos;
            tc->rotation_    = world_rot;
        }
    }
}

void PhysicsSystem3D::dispatch_events(scene::Scene& scene) {
    if (!is_running()) return;
    const auto& registry = scene.registry();

    auto resolve_shape_entity = [&](b3ShapeId shape_id) -> scene::Entity {
        if (!b3Shape_IsValid(shape_id)) return {};
        void* user_data = b3Shape_GetUserData(shape_id);
        if (!user_data) {
            const b3BodyId body = b3Shape_GetBody(shape_id);
            if (b3Body_IsValid(body)) {
                user_data = b3Body_GetUserData(body);
            }
        }
        const entt::entity handle = decode_entity(user_data);
        return (handle != entt::null && registry.valid(handle)) ? scene::Entity{ handle, scene } : scene::Entity{};
    };

    struct EventPair {
        scene::Entity a;
        scene::Entity b;
    };
    std::vector<EventPair> collision_enters;
    std::vector<EventPair> collision_exits;
    std::vector<EventPair> trigger_enters;
    std::vector<EventPair> trigger_exits;

    const b3ContactEvents contacts = b3World_GetContactEvents(world_->handle());
    if (callbacks_.on_collision_enter) {
        collision_enters.reserve(static_cast<std::size_t>(contacts.beginCount));
        for (int i = 0; i < contacts.beginCount; ++i) {
            const auto a = resolve_shape_entity(contacts.beginEvents[i].shapeIdA);
            const auto b = resolve_shape_entity(contacts.beginEvents[i].shapeIdB);
            if (a.valid() && b.valid() && a != b) {
                collision_enters.push_back({ a, b });
            }
        }
    }
    if (callbacks_.on_collision_exit) {
        collision_exits.reserve(static_cast<std::size_t>(contacts.endCount));
        for (int i = 0; i < contacts.endCount; ++i) {
            const auto a = resolve_shape_entity(contacts.endEvents[i].shapeIdA);
            const auto b = resolve_shape_entity(contacts.endEvents[i].shapeIdB);
            if (a.valid() && b.valid() && a != b) {
                collision_exits.push_back({ a, b });
            }
        }
    }

    const b3SensorEvents sensors = b3World_GetSensorEvents(world_->handle());
    if (callbacks_.on_trigger_enter) {
        trigger_enters.reserve(static_cast<std::size_t>(sensors.beginCount));
        for (int i = 0; i < sensors.beginCount; ++i) {
            const auto sensor  = resolve_shape_entity(sensors.beginEvents[i].sensorShapeId);
            const auto visitor = resolve_shape_entity(sensors.beginEvents[i].visitorShapeId);
            if (sensor.valid() && visitor.valid() && sensor != visitor) {
                trigger_enters.push_back({ sensor, visitor });
            }
        }
    }
    if (callbacks_.on_trigger_exit) {
        trigger_exits.reserve(static_cast<std::size_t>(sensors.endCount));
        for (int i = 0; i < sensors.endCount; ++i) {
            const auto sensor  = resolve_shape_entity(sensors.endEvents[i].sensorShapeId);
            const auto visitor = resolve_shape_entity(sensors.endEvents[i].visitorShapeId);
            if (sensor.valid() && visitor.valid() && sensor != visitor) {
                trigger_exits.push_back({ sensor, visitor });
            }
        }
    }

    for (const auto& [a, b]: collision_enters) callbacks_.on_collision_enter(a, b);
    for (const auto& [a, b]: collision_exits)  callbacks_.on_collision_exit(a, b);
    for (const auto& [a, b]: trigger_enters)   callbacks_.on_trigger_enter(a, b);
    for (const auto& [a, b]: trigger_exits)    callbacks_.on_trigger_exit(a, b);
}

void PhysicsSystem3D::update(scene::Scene& scene, float dt) {
    if (!is_running()) return;

    sync_entities(scene);

    const int steps = world_->consume_steps(dt);
    if (steps <= 0) return;

    const float fixed_dt = world_->fixed_timestep();
    for (int i = 0; i < steps; ++i) {
        sync_kinematic_targets(scene, fixed_dt);
        world_->step_fixed();
        dispatch_events(scene);
    }

    sync_dynamic_transforms(scene);
}

void PhysicsSystem3D::set_gravity(glm::vec3 gravity) {
    default_gravity_ = gravity;
    if (is_running()) {
        world_->set_gravity(gravity);
    }
}

glm::vec3 PhysicsSystem3D::gravity() const {
    return is_running() ? world_->gravity() : default_gravity_;
}

int PhysicsSystem3D::body_count() const {
    return is_running() ? world_->body_count() : 0;
}

bool PhysicsSystem3D::has_body(scene::Entity entity) const {
    if (!entity.valid()) return false;
    const auto it = entity_bodies_.find(entity.handle());
    return it != entity_bodies_.end() && b3Body_IsValid(it->second);
}

b3BodyId PhysicsSystem3D::body_id(scene::Entity entity) const {
    if (!entity.valid()) return b3_nullBodyId;
    const auto it = entity_bodies_.find(entity.handle());
    return it != entity_bodies_.end() ? it->second : b3_nullBodyId;
}

void PhysicsSystem3D::apply_force(scene::Entity entity, glm::vec3 force) {
    const b3BodyId id = body_id(entity);
    if (!b3Body_IsValid(id)) return;
    b3Body_ApplyForceToCenter(id, to_b3_vec3(force), true);
}

void PhysicsSystem3D::apply_impulse(scene::Entity entity, glm::vec3 impulse) {
    const b3BodyId id = body_id(entity);
    if (!b3Body_IsValid(id)) return;
    b3Body_ApplyLinearImpulseToCenter(id, to_b3_vec3(impulse), true);
}

glm::vec3 PhysicsSystem3D::get_velocity(scene::Entity entity) const {
    const b3BodyId id = body_id(entity);
    if (!b3Body_IsValid(id)) return { 0.0f, 0.0f, 0.0f };
    return to_glm_vec3(b3Body_GetLinearVelocity(id));
}

void PhysicsSystem3D::set_velocity(scene::Entity entity, glm::vec3 velocity) {
    const b3BodyId id = body_id(entity);
    if (!b3Body_IsValid(id)) return;
    b3Body_SetLinearVelocity(id, to_b3_vec3(velocity));
}

RaycastHit3D PhysicsSystem3D::raycast(glm::vec3 origin, glm::vec3 direction, float max_distance) const {
    RaycastHit3D out;
    if (!is_running() || !scene_ || max_distance <= 0.0f) return out;

    const float dir_len = glm::length(direction);
    if (dir_len <= 1e-6f) return out;

    const glm::vec3 translation = (direction / dir_len) * max_distance;
    const b3QueryFilter filter  = b3DefaultQueryFilter();
    const b3RayResult res       = b3World_CastRayClosest(world_->handle(), to_b3_pos(origin), to_b3_vec3(translation), filter);
    if (!res.hit) return out;

    out.hit      = true;
    out.point    = to_glm_pos(res.point);
    out.normal   = to_glm_vec3(res.normal);
    out.fraction = res.fraction;
    out.distance = res.fraction * max_distance;
    if (b3Shape_IsValid(res.shapeId)) {
        void* user_data = b3Shape_GetUserData(res.shapeId);
        if (!user_data) {
            const b3BodyId body = b3Shape_GetBody(res.shapeId);
            if (b3Body_IsValid(body)) {
                user_data = b3Body_GetUserData(body);
            }
        }
        const entt::entity handle = decode_entity(user_data);
        if (handle != entt::null && scene_->registry().valid(handle)) {
            out.entity = scene::Entity{ handle, *scene_ };
        }
    }
    return out;
}

} // namespace vulcal::physics
