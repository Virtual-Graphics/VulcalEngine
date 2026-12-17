#include "physics/physics3d/physics_system_3d.h"
#include "physics/physics3d/physics_world_3d.h"
#include "resource/resource_provider.h"
#include "scene/components.h"
#include "scene/scene.h"
#include "scene/scene_serializer.h"
#include "script/script_runtime.h"

#include <gtest/gtest.h>

#include <cmath>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

using namespace vulcal::physics;
using namespace vulcal::scene;

class InMemoryProvider final : public vulcal::resource::ResourceProvider {
public:
    void add_text(std::string path, std::string content) {
        files_.insert_or_assign(std::move(path), std::move(content));
    }
    bool contains(std::string_view path) const override {
        return files_.contains(std::string(path));
    }
    std::vector<std::byte> read_binary(std::string_view path) const override {
        const auto text = read_text(path);
        std::vector<std::byte> out(text.size());
        for (std::size_t i = 0; i < text.size(); ++i) out[i] = static_cast<std::byte>(text[i]);
        return out;
    }
    std::string read_text(std::string_view path) const override {
        const auto it = files_.find(std::string(path));
        if (it == files_.end()) throw std::runtime_error("Missing resource: " + std::string(path));
        return it->second;
    }

private:
    std::unordered_map<std::string, std::string> files_;
};

TEST(PhysicsWorld3DTest, GravityAndFixedTimestep) {
    PhysicsWorld3D world({ 0.0f, -9.81f, 0.0f });
    ASSERT_TRUE(world.is_valid());
    EXPECT_NEAR(world.gravity().y, -9.81f, 1e-4f);

    world.set_gravity({ 0.0f, -20.0f, 0.0f });
    EXPECT_NEAR(world.gravity().y, -20.0f, 1e-4f);

    EXPECT_EQ(world.consume_steps(1.0f / 120.0f), 0);
    EXPECT_EQ(world.consume_steps(1.0f / 120.0f), 1);

    // Move semantics transfer ownership cleanly.
    PhysicsWorld3D moved = std::move(world);
    EXPECT_FALSE(world.is_valid());
    EXPECT_TRUE(moved.is_valid());
    EXPECT_NEAR(moved.gravity().y, -20.0f, 1e-4f);
}

TEST(PhysicsSystem3DTest, DynamicBodyFallsAndRestsOnStaticFloor) {
    Scene scene;

    // Floor: collider-only entity should auto-register as a Static body.
    auto floor = scene.create_entity("Floor");
    floor.get_component<TransformComponent>().translation_ = { 0.0f, -0.5f, 0.0f };
    auto& floor_col        = floor.add_component<Collider3DComponent>();
    floor_col.shape_       = Collider3DShape::Box;
    floor_col.half_extents_ = { 10.0f, 0.5f, 10.0f };

    // Falling dynamic box starting at y = 5.0 with half_extents.y = 0.5 -> should rest near y = 0.5.
    auto box = scene.create_entity("Box");
    box.get_component<TransformComponent>().translation_ = { 0.0f, 5.0f, 0.0f };
    box.add_component<RigidBody3DComponent>().type_      = RigidBody3DType::Dynamic;
    auto& box_col        = box.add_component<Collider3DComponent>();
    box_col.shape_       = Collider3DShape::Box;
    box_col.half_extents_ = { 0.5f, 0.5f, 0.5f };

    PhysicsSystem3D physics;
    int collision_enters = 0;
    physics.set_callbacks({
        .on_collision_enter = [&](Entity a, Entity b) {
            if ((a == box && b == floor) || (a == floor && b == box)) {
                ++collision_enters;
            }
        },
    });

    physics.start(scene);
    EXPECT_EQ(physics.body_count(), 2);

    // Simulate 2 seconds at 60 Hz.
    for (int i = 0; i < 120; ++i) {
        physics.update(scene, 1.0f / 60.0f);
    }

    const float final_y = box.get_component<TransformComponent>().translation_.y;
    EXPECT_GT(final_y, 0.4f);
    EXPECT_LT(final_y, 0.65f);
    EXPECT_GE(collision_enters, 1);

    physics.stop();
    EXPECT_EQ(physics.body_count(), 0);
}

TEST(PhysicsSystem3DTest, ImpulseVelocityAndRaycast) {
    Scene scene;

    auto target = scene.create_entity("Target");
    target.get_component<TransformComponent>().translation_ = { 0.0f, 0.0f, 5.0f };
    auto& col  = target.add_component<Collider3DComponent>();
    col.shape_ = Collider3DShape::Sphere;
    col.radius_ = 1.0f;

    auto mover = scene.create_entity("Mover");
    mover.get_component<TransformComponent>().translation_ = { 10.0f, 0.0f, 0.0f };
    auto& rb          = mover.add_component<RigidBody3DComponent>();
    rb.type_          = RigidBody3DType::Dynamic;
    rb.gravity_scale_ = 0.0f;
    mover.add_component<Collider3DComponent>().shape_ = Collider3DShape::Sphere;

    PhysicsSystem3D physics;
    physics.start(scene);

    // Raycast hit against target sphere at z = 5, radius = 1 -> hit near z = 4.
    const auto hit = physics.raycast({ 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, 20.0f);
    ASSERT_TRUE(hit.hit);
    EXPECT_EQ(hit.entity, target);
    EXPECT_NEAR(hit.point.z, 4.0f, 0.05f);
    EXPECT_NEAR(hit.distance, 4.0f, 0.05f);
    EXPECT_NEAR(hit.normal.z, -1.0f, 0.05f);

    // Raycast miss in opposite direction.
    const auto miss = physics.raycast({ 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, -1.0f }, 20.0f);
    EXPECT_FALSE(miss.hit);

    // Velocity & impulse checks.
    physics.set_velocity(mover, { 0.0f, 0.0f, 0.0f });
    physics.apply_impulse(mover, { 5.0f, 0.0f, 0.0f });
    EXPECT_GT(physics.get_velocity(mover).x, 0.1f);

    physics.update(scene, 1.0f / 60.0f);
    EXPECT_GT(mover.get_component<TransformComponent>().translation_.x, 10.0f);

    physics.stop();
}

TEST(PhysicsSystem3DTest, TriggerEnterAndExitEvents) {
    Scene scene;

    // Static trigger volume at origin.
    auto sensor = scene.create_entity("TriggerZone");
    sensor.get_component<TransformComponent>().translation_ = { 0.0f, 0.0f, 0.0f };
    auto& sensor_col        = sensor.add_component<Collider3DComponent>();
    sensor_col.shape_       = Collider3DShape::Box;
    sensor_col.half_extents_ = { 1.0f, 1.0f, 1.0f };
    sensor_col.is_trigger_  = true;

    // Dynamic sphere moving through the trigger zone along +X.
    auto ball = scene.create_entity("Ball");
    ball.get_component<TransformComponent>().translation_ = { -3.0f, 0.0f, 0.0f };
    auto& ball_rb          = ball.add_component<RigidBody3DComponent>();
    ball_rb.type_          = RigidBody3DType::Dynamic;
    ball_rb.gravity_scale_ = 0.0f;
    auto& ball_col         = ball.add_component<Collider3DComponent>();
    ball_col.shape_        = Collider3DShape::Sphere;
    ball_col.radius_       = 0.5f;

    int enter_count = 0;
    int exit_count  = 0;

    PhysicsSystem3D physics;
    physics.set_callbacks({
        .on_trigger_enter = [&](Entity s, Entity v) {
            if (s == sensor && v == ball) ++enter_count;
        },
        .on_trigger_exit = [&](Entity s, Entity v) {
            if (s == sensor && v == ball) ++exit_count;
        },
    });

    physics.start(scene);
    physics.set_velocity(ball, { 6.0f, 0.0f, 0.0f });

    // Move from x = -3 to x = +3 over 1 second -> enters and exits trigger without physical bounce.
    for (int i = 0; i < 70; ++i) {
        physics.update(scene, 1.0f / 60.0f);
    }

    EXPECT_EQ(enter_count, 1);
    EXPECT_EQ(exit_count, 1);
    EXPECT_GT(ball.get_component<TransformComponent>().translation_.x, 2.5f);

    physics.stop();
}

TEST(PhysicsSystem3DTest, HierarchicalChildDynamicTransformSync) {
    Scene scene;

    auto parent = scene.create_entity("Parent");
    parent.get_component<TransformComponent>().translation_ = { 10.0f, 0.0f, 0.0f };

    auto child = scene.create_entity("Child");
    child.get_component<TransformComponent>().translation_ = { 0.0f, 5.0f, 0.0f };
    scene.set_parent(child, parent, false);

    child.add_component<RigidBody3DComponent>().type_ = RigidBody3DType::Dynamic;
    child.add_component<Collider3DComponent>().shape_ = Collider3DShape::Capsule;

    PhysicsSystem3D physics;
    physics.start(scene);

    for (int i = 0; i < 30; ++i) {
        physics.update(scene, 1.0f / 60.0f);
    }

    // Local X should remain ~0 (world X = 10) while local Y drops under gravity.
    const auto local_pos = child.get_component<TransformComponent>().translation_;
    EXPECT_NEAR(local_pos.x, 0.0f, 0.05f);
    EXPECT_LT(local_pos.y, 4.5f);

    physics.stop();
}

TEST(PhysicsSystem3DTest, SceneSerializationRoundTrip) {
    Scene scene;
    auto e = scene.create_entity("Actor");
    auto& rb           = e.add_component<RigidBody3DComponent>();
    rb.type_           = RigidBody3DType::Kinematic;
    rb.linear_damping_ = 0.25f;
    rb.gravity_scale_  = 0.5f;
    rb.fixed_rotation_ = true;
    rb.is_bullet_      = true;

    auto& col         = e.add_component<Collider3DComponent>();
    col.shape_        = Collider3DShape::Capsule;
    col.radius_       = 0.4f;
    col.height_       = 1.8f;
    col.offset_       = { 0.0f, 0.9f, 0.0f };
    col.density_      = 2.0f;
    col.friction_     = 0.8f;
    col.restitution_  = 0.3f;
    col.is_trigger_   = true;

    const auto tmp_path = std::filesystem::temp_directory_path() / "vulcal_physics3d_roundtrip.vscene";
    SceneSerializer::serialize(scene, tmp_path);
    auto loaded = SceneSerializer::deserialize(tmp_path);
    std::error_code ec;
    std::filesystem::remove(tmp_path, ec);
    ASSERT_TRUE(loaded);

    const auto loaded_entity = loaded->find_by_id(e.get_component<IDComponent>().id_);
    ASSERT_TRUE(loaded_entity.valid());
    ASSERT_TRUE(loaded_entity.has_component<RigidBody3DComponent>());
    ASSERT_TRUE(loaded_entity.has_component<Collider3DComponent>());
    EXPECT_EQ(loaded_entity.get_component<RigidBody3DComponent>(), rb);
    EXPECT_EQ(loaded_entity.get_component<Collider3DComponent>(), col);
}

TEST(PhysicsSystem3DTest, LuaApiAndCollisionCallbacks) {
    Scene scene;

    auto floor = scene.create_entity("Floor");
    floor.get_component<TransformComponent>().translation_ = { 0.0f, -0.5f, 0.0f };
    auto& floor_col        = floor.add_component<Collider3DComponent>();
    floor_col.half_extents_ = { 10.0f, 0.5f, 10.0f };

    auto actor = scene.create_entity("Actor");
    actor.get_component<TransformComponent>().translation_ = { 0.0f, 2.0f, 0.0f };
    actor.add_component<RigidBody3DComponent>().type_      = RigidBody3DType::Dynamic;
    actor.add_component<Collider3DComponent>().half_extents_ = { 0.5f, 0.5f, 0.5f };
    actor.add_component<ScriptComponent>().script_path_    = "scripts/actor.lua";

    InMemoryProvider resources;
    resources.add_text("scripts/actor.lua", R"(
        hit_floor = false
        ray_hit_name = ""

        function on_create()
            local gx, gy, gz = Physics3D.get_gravity()
            assert(gy < -9.0)
            assert(Physics3D.body_count() == 2)
            local hit = Physics3D.raycast(0, 1.0, 0, 0, -1, 0, 10.0)
            assert(hit ~= nil)
            ray_hit_name = hit.entity.name
            entity:apply_impulse(0, -2.0, 0)
        end

        function on_collision_enter(other)
            if other.name == "Floor" then
                hit_floor = true
                -- Record success via scale.x so C++ test can inspect it cleanly.
                entity:set_scale(2.0, 1.0, 1.0)
            end
        end
    )");

    PhysicsSystem3D physics;
    vulcal::script::ScriptRuntime scripts;
    scripts.set_physics_system_3d(&physics);

    physics.start(scene);
    scripts.start(scene, resources);

    for (int i = 0; i < 90; ++i) {
        scripts.update(1.0f / 60.0f);
        physics.update(scene, 1.0f / 60.0f);
    }

    EXPECT_FLOAT_EQ(actor.get_component<TransformComponent>().scale_.x, 2.0f);

    scripts.stop();
    scripts.set_physics_system_3d(nullptr);
    physics.stop();
}

} // namespace
