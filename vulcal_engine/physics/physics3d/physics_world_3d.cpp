#include "physics/physics3d/physics_world_3d.h"

#include <algorithm>
#include <utility>

namespace vulcal::physics {

PhysicsWorld3D::PhysicsWorld3D(glm::vec3 gravity) {
    b3WorldDef def = b3DefaultWorldDef();
    def.gravity    = to_b3_vec3(gravity);
    world_id_      = b3CreateWorld(&def);
}

PhysicsWorld3D::~PhysicsWorld3D() {
    destroy();
}

PhysicsWorld3D::PhysicsWorld3D(PhysicsWorld3D&& other) noexcept
    : world_id_(std::exchange(other.world_id_, b3_nullWorldId))
    , fixed_dt_(other.fixed_dt_)
    , sub_step_count_(other.sub_step_count_)
    , max_sub_steps_(other.max_sub_steps_)
    , accumulator_(other.accumulator_) {}

PhysicsWorld3D& PhysicsWorld3D::operator=(PhysicsWorld3D&& other) noexcept {
    if (this != &other) {
        destroy();
        world_id_       = std::exchange(other.world_id_, b3_nullWorldId);
        fixed_dt_       = other.fixed_dt_;
        sub_step_count_ = other.sub_step_count_;
        max_sub_steps_  = other.max_sub_steps_;
        accumulator_    = other.accumulator_;
    }
    return *this;
}

void PhysicsWorld3D::destroy() noexcept {
    if (b3World_IsValid(world_id_)) {
        b3DestroyWorld(world_id_);
    }
    world_id_ = b3_nullWorldId;
}

bool PhysicsWorld3D::is_valid() const noexcept {
    return b3World_IsValid(world_id_);
}

int PhysicsWorld3D::consume_steps(float dt) {
    if (!is_valid() || dt <= 0.0f) return 0;

    // Clamp huge frame spikes (e.g. debugger pauses) so simulation never spirals.
    accumulator_ += std::min(dt, 0.25f);
    int steps = 0;
    while (accumulator_ >= fixed_dt_ && steps < max_sub_steps_) {
        accumulator_ -= fixed_dt_;
        ++steps;
    }
    if (steps == max_sub_steps_ && accumulator_ > fixed_dt_) {
        accumulator_ = 0.0f;
    }
    return steps;
}

void PhysicsWorld3D::step_fixed() {
    if (!is_valid()) return;
    b3World_Step(world_id_, fixed_dt_, sub_step_count_);
}

int PhysicsWorld3D::step(float dt) {
    const int steps = consume_steps(dt);
    for (int i = 0; i < steps; ++i) {
        step_fixed();
    }
    return steps;
}

void PhysicsWorld3D::set_gravity(glm::vec3 gravity) {
    if (!is_valid()) return;
    b3World_SetGravity(world_id_, to_b3_vec3(gravity));
}

glm::vec3 PhysicsWorld3D::gravity() const {
    if (!is_valid()) return { 0.0f, 0.0f, 0.0f };
    return to_glm_vec3(b3World_GetGravity(world_id_));
}

int PhysicsWorld3D::body_count() const {
    if (!is_valid()) return 0;
    return b3World_GetCounters(world_id_).bodyCount;
}

void PhysicsWorld3D::set_fixed_timestep(float dt) noexcept {
    fixed_dt_ = std::clamp(dt, 1.0f / 240.0f, 1.0f / 15.0f);
}

void PhysicsWorld3D::set_sub_step_count(int count) noexcept {
    sub_step_count_ = std::clamp(count, 1, 16);
}

void PhysicsWorld3D::set_max_sub_steps(int count) noexcept {
    max_sub_steps_ = std::clamp(count, 1, 16);
}

} // namespace vulcal::physics
