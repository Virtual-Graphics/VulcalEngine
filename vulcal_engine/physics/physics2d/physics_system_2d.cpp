#include "physics/physics2d/physics_system_2d.h"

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

float extract_z_angle(const glm::quat& q) noexcept {
    const glm::quat n = base::math::safe_normalize(q);
    return std::atan2(2.0f * (n.w * n.z + n.x * n.y), 1.0f - 2.0f * (n.y * n.y + n.z * n.z));
}

b2BodyType to_b2_body_type(scene::RigidBody2DType type) noexcept {
    switch (type) {
        case scene::RigidBody2DType::Static:    return b2_staticBody;
        case scene::RigidBody2DType::Kinematic: return b2_kinematicBody;
        case scene::RigidBody2DType::Dynamic:   return b2_dynamicBody;
    }
    return b2_dynamicBody;
}

void attach_collider_shape(b2BodyId body_id, const scene::Collider2DComponent& collider, const glm::vec3& world_scale,
                           void* user_data) {
    const glm::vec2 abs_scale{
        std::max(std::abs(world_scale.x), kMinColliderExtent),
        std::max(std::abs(world_scale.y), kMinColliderExtent),
    };
    const b2Vec2 scaled_offset{
        collider.offset_.x * world_scale.x,
        collider.offset_.y * world_scale.y,
    };

    b2ShapeDef shape_def            = b2DefaultShapeDef();
    shape_def.userData              = user_data;
    shape_def.density               = std::max(0.0f, collider.density_);
    shape_def.material.friction     = std::clamp(collider.friction_, 0.0f, 1.0f);
    shape_def.material.restitution  = std::clamp(collider.restitution_, 0.0f, 1.0f);
    shape_def.isSensor              = collider.is_trigger_;
    shape_def.enableSensorEvents    = true;
    shape_def.enableContactEvents   = !collider.is_trigger_;

    switch (collider.shape_) {
        case scene::Collider2DShape::Box: {
            const float hx = std::max(collider.half_extents_.x * abs_scale.x, kMinColliderExtent);
            const float hy = std::max(collider.half_extents_.y * abs_scale.y, kMinColliderExtent);
            const b2Polygon box = b2MakeOffsetBox(hx, hy, scaled_offset, b2Rot_identity);
            b2CreatePolygonShape(body_id, &shape_def, &box);
            break;
        }
        case scene::Collider2DShape::Circle: {
            const float max_scale = std::max(abs_scale.x, abs_scale.y);
            const float radius    = std::max(collider.radius_ * max_scale, kMinColliderExtent);
            const b2Circle circle = { scaled_offset, radius };
            b2CreateCircleShape(body_id, &shape_def, &circle);
            break;
        }
        case scene::Collider2DShape::Capsule: {
            const float radius       = std::max(collider.radius_ * abs_scale.x, kMinColliderExtent);
            const float total_height = std::max(collider.height_ * abs_scale.y, radius * 2.0f);
            const float half_segment = std::max(0.0f, total_height * 0.5f - radius);
            const b2Capsule capsule  = {
                { scaled_offset.x, scaled_offset.y - half_segment },
                { scaled_offset.x, scaled_offset.y + half_segment },
                radius,
            };
            b2CreateCapsuleShape(body_id, &shape_def, &capsule);
            break;
        }
    }
}

} // namespace

void* PhysicsSystem2D::encode_entity(entt::entity entity) noexcept {
    return reinterpret_cast<void*>(static_cast<std::uintptr_t>(entt::to_integral(entity)) + 1u);
}

entt::entity PhysicsSystem2D::decode_entity(void* user_data) noexcept {
    const auto raw = reinterpret_cast<std::uintptr_t>(user_data);
    if (raw == 0u) return entt::null;
    return static_cast<entt::entity>(static_cast<entt::id_type>(raw - 1u));
}

void PhysicsSystem2D::start(scene::Scene& scene) {
    stop();
    scene_ = &scene;
    world_.emplace(default_gravity_);
    sync_entities(scene);
}

void PhysicsSystem2D::stop() {
    entity_bodies_.clear();
    world_.reset();
    scene_ = nullptr;
}

void PhysicsSystem2D::create_body_for_entity(scene::Scene& scene, entt::entity entity) {
    if (!is_running() || entity_bodies_.contains(entity)) return;

    const auto& registry = scene.registry();
    const auto* rb       = registry.try_get<scene::RigidBody2DComponent>(entity);
    const auto* collider = registry.try_get<scene::Collider2DComponent>(entity);
    if (!rb && !collider) return;

    const glm::mat4 world_mat = scene.world_transform(entity);
    const auto trs            = base::math::decompose_trs(world_mat).value_or(base::math::TRS{});
    void* user_data           = encode_entity(entity);

    b2BodyDef body_def = b2DefaultBodyDef();
    body_def.type      = rb ? to_b2_body_type(rb->type_) : b2_staticBody;
    body_def.position  = { trs.translation_.x, trs.translation_.y };
    body_def.rotation  = b2MakeRot(extract_z_angle(trs.rotation_));
    body_def.userData  = user_data;

    if (rb) {
        body_def.linearDamping  = std::max(0.0f, rb->linear_damping_);
        body_def.angularDamping = std::max(0.0f, rb->angular_damping_);
        body_def.gravityScale   = rb->gravity_scale_;
        body_def.fixedRotation  = rb->fixed_rotation_;
        body_def.isBullet       = rb->is_bullet_;
    }

    const b2BodyId body_id = b2CreateBody(world_->handle(), &body_def);
    if (!b2Body_IsValid(body_id)) return;

    if (collider) {
        attach_collider_shape(body_id, *collider, trs.scale_, user_data);
    }

    entity_bodies_.emplace(entity, body_id);
}

void PhysicsSystem2D::sync_entities(scene::Scene& scene) {
    if (!is_running()) return;
    auto& registry = scene.registry();

    for (auto it = entity_bodies_.begin(); it != entity_bodies_.end();) {
        const entt::entity entity = it->first;
        const bool keep = registry.valid(entity) &&
                          (registry.all_of<scene::RigidBody2DComponent>(entity) ||
                           registry.all_of<scene::Collider2DComponent>(entity));
        if (!keep) {
            if (b2Body_IsValid(it->second)) {
                b2DestroyBody(it->second);
            }
            it = entity_bodies_.erase(it);
        } else {
            ++it;
        }
    }

    for (auto entity: registry.view<scene::RigidBody2DComponent>()) {
        if (!entity_bodies_.contains(entity)) {
            create_body_for_entity(scene, entity);
        }
    }
    for (auto entity: registry.view<scene::Collider2DComponent>()) {
        if (!entity_bodies_.contains(entity)) {
            create_body_for_entity(scene, entity);
        }
    }
}

void PhysicsSystem2D::sync_kinematic_targets(scene::Scene& scene, float step_dt) {
    if (!is_running() || step_dt <= 0.0f) return;
    auto& registry = scene.registry();

    for (const auto& [entity, body_id]: entity_bodies_) {
        if (!b2Body_IsValid(body_id) || b2Body_GetType(body_id) != b2_kinematicBody) continue;
        if (!registry.valid(entity)) continue;

        const glm::mat4 world_mat = scene.world_transform(entity);
        const auto trs            = base::math::decompose_trs(world_mat).value_or(base::math::TRS{});
        const b2Transform target  = {
            { trs.translation_.x, trs.translation_.y },
            b2MakeRot(extract_z_angle(trs.rotation_)),
        };
        b2Body_SetTargetTransform(body_id, target, step_dt);
    }
}

void PhysicsSystem2D::sync_dynamic_transforms(scene::Scene& scene) {
    if (!is_running()) return;
    auto& registry = scene.registry();

    for (const auto& [entity, body_id]: entity_bodies_) {
        if (!b2Body_IsValid(body_id) || b2Body_GetType(body_id) != b2_dynamicBody) continue;
        if (!registry.valid(entity)) continue;

        auto* tc = registry.try_get<scene::TransformComponent>(entity);
        if (!tc) continue;

        const b2Transform body_transform = b2Body_GetTransform(body_id);
        const float world_angle          = b2Rot_GetAngle(body_transform.q);
        const glm::quat world_rot        = glm::angleAxis(world_angle, glm::vec3{ 0.0f, 0.0f, 1.0f });

        const auto* hierarchy     = registry.try_get<scene::HierarchyComponent>(entity);
        const entt::entity parent = (hierarchy && hierarchy->parent_ != entt::null && registry.valid(hierarchy->parent_))
                                            ? hierarchy->parent_
                                            : entt::null;
        if (parent != entt::null) {
            const glm::mat4 parent_world = scene.world_transform(parent);
            const auto parent_trs        = base::math::decompose_trs(parent_world).value_or(base::math::TRS{});
            const glm::vec3 world_pos{ body_transform.p.x, body_transform.p.y, parent_trs.translation_.z + tc->translation_.z };
            const glm::mat4 inv_parent   = glm::inverse(parent_world);
            tc->translation_.x           = (inv_parent * glm::vec4(world_pos, 1.0f)).x;
            tc->translation_.y           = (inv_parent * glm::vec4(world_pos, 1.0f)).y;
            tc->rotation_                = base::math::safe_normalize(glm::inverse(parent_trs.rotation_) * world_rot);
        } else {
            tc->translation_.x = body_transform.p.x;
            tc->translation_.y = body_transform.p.y;
            tc->rotation_      = world_rot;
        }
    }
}

void PhysicsSystem2D::dispatch_events(scene::Scene& scene) {
    if (!is_running()) return;
    const auto& registry = scene.registry();

    auto resolve_shape_entity = [&](b2ShapeId shape_id) -> scene::Entity {
        if (!b2Shape_IsValid(shape_id)) return {};
        void* user_data = b2Shape_GetUserData(shape_id);
        if (!user_data) {
            const b2BodyId body = b2Shape_GetBody(shape_id);
            if (b2Body_IsValid(body)) {
                user_data = b2Body_GetUserData(body);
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

    const b2ContactEvents contacts = b2World_GetContactEvents(world_->handle());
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

    const b2SensorEvents sensors = b2World_GetSensorEvents(world_->handle());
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

void PhysicsSystem2D::update(scene::Scene& scene, float dt) {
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

void PhysicsSystem2D::set_gravity(glm::vec2 gravity) {
    default_gravity_ = gravity;
    if (is_running()) {
        world_->set_gravity(gravity);
    }
}

glm::vec2 PhysicsSystem2D::gravity() const {
    return is_running() ? world_->gravity() : default_gravity_;
}

int PhysicsSystem2D::body_count() const {
    return is_running() ? world_->body_count() : 0;
}

bool PhysicsSystem2D::has_body(scene::Entity entity) const {
    if (!entity.valid()) return false;
    const auto it = entity_bodies_.find(entity.handle());
    return it != entity_bodies_.end() && b2Body_IsValid(it->second);
}

b2BodyId PhysicsSystem2D::body_id(scene::Entity entity) const {
    if (!entity.valid()) return b2_nullBodyId;
    const auto it = entity_bodies_.find(entity.handle());
    return it != entity_bodies_.end() ? it->second : b2_nullBodyId;
}

void PhysicsSystem2D::apply_force(scene::Entity entity, glm::vec2 force) {
    const b2BodyId id = body_id(entity);
    if (!b2Body_IsValid(id)) return;
    b2Body_ApplyForceToCenter(id, to_b2_vec2(force), true);
}

void PhysicsSystem2D::apply_impulse(scene::Entity entity, glm::vec2 impulse) {
    const b2BodyId id = body_id(entity);
    if (!b2Body_IsValid(id)) return;
    b2Body_ApplyLinearImpulseToCenter(id, to_b2_vec2(impulse), true);
}

glm::vec2 PhysicsSystem2D::get_velocity(scene::Entity entity) const {
    const b2BodyId id = body_id(entity);
    if (!b2Body_IsValid(id)) return { 0.0f, 0.0f };
    return to_glm_vec2(b2Body_GetLinearVelocity(id));
}

void PhysicsSystem2D::set_velocity(scene::Entity entity, glm::vec2 velocity) {
    const b2BodyId id = body_id(entity);
    if (!b2Body_IsValid(id)) return;
    b2Body_SetLinearVelocity(id, to_b2_vec2(velocity));
}

RaycastHit2D PhysicsSystem2D::raycast(glm::vec2 origin, glm::vec2 direction, float max_distance) const {
    RaycastHit2D out;
    if (!is_running() || !scene_ || max_distance <= 0.0f) return out;

    const float dir_len = glm::length(direction);
    if (dir_len <= 1e-6f) return out;

    const glm::vec2 translation = (direction / dir_len) * max_distance;
    const b2QueryFilter filter  = b2DefaultQueryFilter();
    const b2RayResult res       = b2World_CastRayClosest(world_->handle(), to_b2_vec2(origin), to_b2_vec2(translation), filter);
    if (!res.hit) return out;

    out.hit      = true;
    out.point    = to_glm_vec2(res.point);
    out.normal   = to_glm_vec2(res.normal);
    out.fraction = res.fraction;
    out.distance = res.fraction * max_distance;
    if (b2Shape_IsValid(res.shapeId)) {
        void* user_data = b2Shape_GetUserData(res.shapeId);
        if (!user_data) {
            const b2BodyId body = b2Shape_GetBody(res.shapeId);
            if (b2Body_IsValid(body)) {
                user_data = b2Body_GetUserData(body);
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
