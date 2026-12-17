#include "physics/physics2d/physics_system_2d.h"
#include "physics/physics2d/physics_world_2d.h"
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

TEST(PhysicsWorld2DTest, GravityAndFixedTimestep) {
    PhysicsWorld2D world({ 0.0f, -9.81f });
    ASSERT_TRUE(world.is_valid());
    EXPECT_NEAR(world.gravity().y, -9.81f, 1e-4f);

    world.set_gravity({ 0.0f, -20.0f });
    EXPECT_NEAR(world.gravity().y, -20.0f, 1e-4f);

    EXPECT_EQ(world.consume_steps(1.0f / 120.0f), 0);
    EXPECT_EQ(world.consume_steps(1.0f / 120.0f), 1);

    PhysicsWorld2D moved = std::move(world);
    EXPECT_FALSE(world.is_valid());
    EXPECT_TRUE(moved.is_valid());
    EXPECT_NEAR(moved.gravity().y, -20.0f, 1e-4f);
}

TEST(PhysicsSystem2DTest, DynamicBodyFallsAndRestsOnStaticFloor) {
    Scene scene;

    auto floor = scene.create_entity("Floor");
    floor.get_component<TransformComponent>().translation_ = { 0.0f, -0.5f, 0.0f };
    auto& floor_col         = floor.add_component<Collider2DComponent>();
    floor_col.shape_        = Collider2DShape::Box;
    floor_col.half_extents_ = { 10.0f, 0.5f };

    auto box = scene.create_entity("Box");
    box.get_component<TransformComponent>().translation_ = { 0.0f, 5.0f, 0.0f };
    box.add_component<RigidBody2DComponent>().type_      = RigidBody2DType::Dynamic;
    auto& box_col         = box.add_component<Collider2DComponent>();
    box_col.shape_        = Collider2DShape::Box;
    box_col.half_extents_ = { 0.5f, 0.5f };

    PhysicsSystem2D physics;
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

TEST(PhysicsSystem2DTest, ImpulseVelocityAndRaycast) {
    Scene scene;

    auto target = scene.create_entity("Target");
    target.get_component<TransformComponent>().translation_ = { 5.0f, 0.0f, 0.0f };
    auto& col   = target.add_component<Collider2DComponent>();
    col.shape_  = Collider2DShape::Circle;
    col.radius_ = 1.0f;

    auto mover = scene.create_entity("Mover");
    mover.get_component<TransformComponent>().translation_ = { 0.0f, 10.0f, 0.0f };
    auto& rb          = mover.add_component<RigidBody2DComponent>();
    rb.type_          = RigidBody2DType::Dynamic;
    rb.gravity_scale_ = 0.0f;
    mover.add_component<Collider2DComponent>().shape_ = Collider2DShape::Circle;

    PhysicsSystem2D physics;
    physics.start(scene);

    const auto hit = physics.raycast({ 0.0f, 0.0f }, { 1.0f, 0.0f }, 20.0f);
    ASSERT_TRUE(hit.hit);
    EXPECT_EQ(hit.entity, target);
    EXPECT_NEAR(hit.point.x, 4.0f, 0.05f);
    EXPECT_NEAR(hit.distance, 4.0f, 0.05f);
    EXPECT_NEAR(hit.normal.x, -1.0f, 0.05f);

    const auto miss = physics.raycast({ 0.0f, 0.0f }, { -1.0f, 0.0f }, 20.0f);
    EXPECT_FALSE(miss.hit);

    physics.set_velocity(mover, { 0.0f, 0.0f });
    physics.apply_impulse(mover, { 5.0f, 0.0f });
    EXPECT_GT(physics.get_velocity(mover).x, 0.1f);

    physics.update(scene, 1.0f / 60.0f);
    EXPECT_GT(mover.get_component<TransformComponent>().translation_.x, 0.0f);

    physics.stop();
}

TEST(PhysicsSystem2DTest, TriggerEnterAndExitEvents) {
    Scene scene;

    auto sensor = scene.create_entity("TriggerZone");
    sensor.get_component<TransformComponent>().translation_ = { 0.0f, 0.0f, 0.0f };
    auto& sensor_col         = sensor.add_component<Collider2DComponent>();
    sensor_col.shape_        = Collider2DShape::Box;
    sensor_col.half_extents_ = { 1.0f, 1.0f };
    sensor_col.is_trigger_   = true;

    auto ball = scene.create_entity("Ball");
    ball.get_component<TransformComponent>().translation_ = { -3.0f, 0.0f, 0.0f };
    auto& ball_rb          = ball.add_component<RigidBody2DComponent>();
    ball_rb.type_          = RigidBody2DType::Dynamic;
    ball_rb.gravity_scale_ = 0.0f;
    auto& ball_col         = ball.add_component<Collider2DComponent>();
    ball_col.shape_        = Collider2DShape::Circle;
    ball_col.radius_       = 0.5f;

    int enter_count = 0;
    int exit_count  = 0;

    PhysicsSystem2D physics;
    physics.set_callbacks({
        .on_trigger_enter = [&](Entity s, Entity v) {
            if (s == sensor && v == ball) ++enter_count;
        },
        .on_trigger_exit = [&](Entity s, Entity v) {
            if (s == sensor && v == ball) ++exit_count;
        },
    });

    physics.start(scene);
    physics.set_velocity(ball, { 6.0f, 0.0f });

    for (int i = 0; i < 70; ++i) {
        physics.update(scene, 1.0f / 60.0f);
    }

    EXPECT_EQ(enter_count, 1);
    EXPECT_EQ(exit_count, 1);
    EXPECT_GT(ball.get_component<TransformComponent>().translation_.x, 2.5f);

    physics.stop();
}

TEST(PhysicsSystem2DTest, HierarchicalChildDynamicTransformSync) {
    Scene scene;

    auto parent = scene.create_entity("Parent");
    parent.get_component<TransformComponent>().translation_ = { 10.0f, 0.0f, 0.0f };

    auto child = scene.create_entity("Child");
    child.get_component<TransformComponent>().translation_ = { 0.0f, 5.0f, 0.0f };
    scene.set_parent(child, parent, false);

    child.add_component<RigidBody2DComponent>().type_ = RigidBody2DType::Dynamic;
    child.add_component<Collider2DComponent>().shape_ = Collider2DShape::Capsule;

    PhysicsSystem2D physics;
    physics.start(scene);

    for (int i = 0; i < 30; ++i) {
        physics.update(scene, 1.0f / 60.0f);
    }

    const auto local_pos = child.get_component<TransformComponent>().translation_;
    EXPECT_NEAR(local_pos.x, 0.0f, 0.05f);
    EXPECT_LT(local_pos.y, 4.5f);

    physics.stop();
}

TEST(PhysicsSystem2DTest, SceneSerializationRoundTrip) {
    Scene scene;
    auto e = scene.create_entity("Actor2D");
    auto& rb           = e.add_component<RigidBody2DComponent>();
    rb.type_           = RigidBody2DType::Kinematic;
    rb.linear_damping_ = 0.25f;
    rb.gravity_scale_  = 0.5f;
    rb.fixed_rotation_ = true;
    rb.is_bullet_      = true;

    auto& col         = e.add_component<Collider2DComponent>();
    col.shape_        = Collider2DShape::Capsule;
    col.radius_       = 0.4f;
    col.height_       = 1.8f;
    col.offset_       = { 0.0f, 0.9f };
    col.density_      = 2.0f;
    col.friction_     = 0.8f;
    col.restitution_  = 0.3f;
    col.is_trigger_   = true;

    const auto tmp_path = std::filesystem::temp_directory_path() / "vulcal_physics2d_roundtrip.vscene";
    SceneSerializer::serialize(scene, tmp_path);
    auto loaded = SceneSerializer::deserialize(tmp_path);
    std::error_code ec;
    std::filesystem::remove(tmp_path, ec);
    ASSERT_TRUE(loaded);

    const auto loaded_entity = loaded->find_by_id(e.get_component<IDComponent>().id_);
    ASSERT_TRUE(loaded_entity.valid());
    ASSERT_TRUE(loaded_entity.has_component<RigidBody2DComponent>());
    ASSERT_TRUE(loaded_entity.has_component<Collider2DComponent>());
    EXPECT_EQ(loaded_entity.get_component<RigidBody2DComponent>(), rb);
    EXPECT_EQ(loaded_entity.get_component<Collider2DComponent>(), col);
}

TEST(PhysicsSystem2DTest, LuaApiAndCollisionCallbacks) {
    Scene scene;

    auto floor = scene.create_entity("Floor");
    floor.get_component<TransformComponent>().translation_ = { 0.0f, -0.5f, 0.0f };
    auto& floor_col         = floor.add_component<Collider2DComponent>();
    floor_col.half_extents_ = { 10.0f, 0.5f };

    auto actor = scene.create_entity("Actor");
    actor.get_component<TransformComponent>().translation_ = { 0.0f, 2.0f, 0.0f };
    actor.add_component<RigidBody2DComponent>().type_      = RigidBody2DType::Dynamic;
    actor.add_component<Collider2DComponent>().half_extents_ = { 0.5f, 0.5f };
    actor.add_component<ScriptComponent>().script_path_    = "scripts/actor2d.lua";

    InMemoryProvider resources;
    resources.add_text("scripts/actor2d.lua", R"(
        function on_create()
            local gx, gy = Physics2D.get_gravity()
            assert(gy < -9.0)
            assert(Physics2D.body_count() == 2)
            local hit = Physics2D.raycast(0, 1.0, 0, -1, 10.0)
            assert(hit ~= nil)
            assert(hit.entity.name == "Floor")
            entity:apply_impulse_2d(0, -2.0)
        end

        function on_collision_enter(other)
            if other.name == "Floor" then
                entity:set_scale(2.0, 1.0, 1.0)
            end
        end
    )");

    PhysicsSystem2D physics;
    vulcal::script::ScriptRuntime scripts;
    scripts.set_physics_system_2d(&physics);

    physics.start(scene);
    scripts.start(scene, resources);

    for (int i = 0; i < 90; ++i) {
        scripts.update(1.0f / 60.0f);
        physics.update(scene, 1.0f / 60.0f);
    }

    EXPECT_FLOAT_EQ(actor.get_component<TransformComponent>().scale_.x, 2.0f);

    scripts.stop();
    scripts.set_physics_system_2d(nullptr);
    physics.stop();
}

} // namespace
