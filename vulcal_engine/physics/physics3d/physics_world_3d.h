#pragma once

#include <box3d/box3d.h>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace vulcal::physics {

inline b3Vec3 to_b3_vec3(const glm::vec3& v) noexcept {
    return { v.x, v.y, v.z };
}

inline b3Pos to_b3_pos(const glm::vec3& v) noexcept {
    return { v.x, v.y, v.z };
}

inline glm::vec3 to_glm_vec3(const b3Vec3& v) noexcept {
    return { v.x, v.y, v.z };
}

#if defined(BOX3D_DOUBLE_PRECISION)
inline glm::vec3 to_glm_pos(const b3Pos& p) noexcept {
    return { static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z) };
}
#else
inline glm::vec3 to_glm_pos(const b3Pos& p) noexcept {
    return { p.x, p.y, p.z };
}
#endif

inline b3Quat to_b3_quat(const glm::quat& q) noexcept {
    return { { q.x, q.y, q.z }, q.w };
}

inline glm::quat to_glm_quat(const b3Quat& q) noexcept {
    return { q.s, q.v.x, q.v.y, q.v.z };
}

// Thin RAII wrapper around Erin Catto's Box3D b3WorldId with fixed-timestep accumulation.
class PhysicsWorld3D {
public:
    explicit PhysicsWorld3D(glm::vec3 gravity = { 0.0f, -9.81f, 0.0f });
    ~PhysicsWorld3D();

    PhysicsWorld3D(const PhysicsWorld3D&)            = delete;
    PhysicsWorld3D& operator=(const PhysicsWorld3D&) = delete;
    PhysicsWorld3D(PhysicsWorld3D&& other) noexcept;
    PhysicsWorld3D& operator=(PhysicsWorld3D&& other) noexcept;

    bool is_valid() const noexcept;
    b3WorldId handle() const noexcept { return world_id_; }

    // Accumulates frame dt and returns how many fixed steps should be executed this frame.
    int consume_steps(float dt);
    // Executes a single fixed step of fixed_timestep() seconds.
    void step_fixed();
    // Convenience: runs consume_steps(dt) fixed steps in a row.
    int step(float dt);

    void set_gravity(glm::vec3 gravity);
    glm::vec3 gravity() const;
    int body_count() const;

    float fixed_timestep() const noexcept { return fixed_dt_; }
    void set_fixed_timestep(float dt) noexcept;

    int sub_step_count() const noexcept { return sub_step_count_; }
    void set_sub_step_count(int count) noexcept;

    int max_sub_steps() const noexcept { return max_sub_steps_; }
    void set_max_sub_steps(int count) noexcept;

private:
    void destroy() noexcept;

    b3WorldId world_id_  = b3_nullWorldId;
    float fixed_dt_      = 1.0f / 60.0f;
    int sub_step_count_  = 4;
    int max_sub_steps_   = 4;
    float accumulator_   = 0.0f;
};

} // namespace vulcal::physics
