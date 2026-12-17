#pragma once

#include <box2d/box2d.h>
#include <glm/glm.hpp>

namespace vulcal::physics {

inline b2Vec2 to_b2_vec2(const glm::vec2& v) noexcept {
    return { v.x, v.y };
}

inline glm::vec2 to_glm_vec2(const b2Vec2& v) noexcept {
    return { v.x, v.y };
}

// Thin RAII wrapper around Erin Catto's Box2D b2WorldId with fixed-timestep accumulation.
class PhysicsWorld2D {
public:
    explicit PhysicsWorld2D(glm::vec2 gravity = { 0.0f, -9.81f });
    ~PhysicsWorld2D();

    PhysicsWorld2D(const PhysicsWorld2D&)            = delete;
    PhysicsWorld2D& operator=(const PhysicsWorld2D&) = delete;
    PhysicsWorld2D(PhysicsWorld2D&& other) noexcept;
    PhysicsWorld2D& operator=(PhysicsWorld2D&& other) noexcept;

    bool is_valid() const noexcept;
    b2WorldId handle() const noexcept { return world_id_; }

    // Accumulates frame dt and returns how many fixed steps should be executed this frame.
    int consume_steps(float dt);
    // Executes a single fixed step of fixed_timestep() seconds.
    void step_fixed();
    // Convenience: runs consume_steps(dt) fixed steps in a row.
    int step(float dt);

    void set_gravity(glm::vec2 gravity);
    glm::vec2 gravity() const;
    int body_count() const;

    float fixed_timestep() const noexcept { return fixed_dt_; }
    void set_fixed_timestep(float dt) noexcept;

    int sub_step_count() const noexcept { return sub_step_count_; }
    void set_sub_step_count(int count) noexcept;

    int max_sub_steps() const noexcept { return max_sub_steps_; }
    void set_max_sub_steps(int count) noexcept;

private:
    void destroy() noexcept;

    b2WorldId world_id_ = b2_nullWorldId;
    float fixed_dt_     = 1.0f / 60.0f;
    int sub_step_count_ = 4;
    int max_sub_steps_  = 4;
    float accumulator_  = 0.0f;
};

} // namespace vulcal::physics
