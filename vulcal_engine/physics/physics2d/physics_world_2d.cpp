#include "physics/physics2d/physics_world_2d.h"

#include <algorithm>
#include <utility>

namespace vulcal::physics {

PhysicsWorld2D::PhysicsWorld2D(glm::vec2 gravity) {
    b2WorldDef def = b2DefaultWorldDef();
    def.gravity    = to_b2_vec2(gravity);
    world_id_      = b2CreateWorld(&def);
}

PhysicsWorld2D::~PhysicsWorld2D() {
    destroy();
}

PhysicsWorld2D::PhysicsWorld2D(PhysicsWorld2D&& other) noexcept
    : world_id_(std::exchange(other.world_id_, b2_nullWorldId))
    , fixed_dt_(other.fixed_dt_)
    , sub_step_count_(other.sub_step_count_)
    , max_sub_steps_(other.max_sub_steps_)
    , accumulator_(other.accumulator_) {}

PhysicsWorld2D& PhysicsWorld2D::operator=(PhysicsWorld2D&& other) noexcept {
    if (this != &other) {
        destroy();
        world_id_       = std::exchange(other.world_id_, b2_nullWorldId);
        fixed_dt_       = other.fixed_dt_;
        sub_step_count_ = other.sub_step_count_;
        max_sub_steps_  = other.max_sub_steps_;
        accumulator_    = other.accumulator_;
    }
    return *this;
}

void PhysicsWorld2D::destroy() noexcept {
    if (b2World_IsValid(world_id_)) {
        b2DestroyWorld(world_id_);
    }
    world_id_ = b2_nullWorldId;
}

bool PhysicsWorld2D::is_valid() const noexcept {
    return b2World_IsValid(world_id_);
}

int PhysicsWorld2D::consume_steps(float dt) {
    if (!is_valid() || dt <= 0.0f) return 0;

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

void PhysicsWorld2D::step_fixed() {
    if (!is_valid()) return;
    b2World_Step(world_id_, fixed_dt_, sub_step_count_);
}

int PhysicsWorld2D::step(float dt) {
    const int steps = consume_steps(dt);
    for (int i = 0; i < steps; ++i) {
        step_fixed();
    }
    return steps;
}

void PhysicsWorld2D::set_gravity(glm::vec2 gravity) {
    if (!is_valid()) return;
    b2World_SetGravity(world_id_, to_b2_vec2(gravity));
}

glm::vec2 PhysicsWorld2D::gravity() const {
    if (!is_valid()) return { 0.0f, 0.0f };
    return to_glm_vec2(b2World_GetGravity(world_id_));
}

int PhysicsWorld2D::body_count() const {
    if (!is_valid()) return 0;
    return b2World_GetCounters(world_id_).bodyCount;
}

void PhysicsWorld2D::set_fixed_timestep(float dt) noexcept {
    fixed_dt_ = std::clamp(dt, 1.0f / 240.0f, 1.0f / 15.0f);
}

void PhysicsWorld2D::set_sub_step_count(int count) noexcept {
    sub_step_count_ = std::clamp(count, 1, 16);
}

void PhysicsWorld2D::set_max_sub_steps(int count) noexcept {
    max_sub_steps_ = std::clamp(count, 1, 16);
}

} // namespace vulcal::physics
