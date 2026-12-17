#include "asset/asset_manager.h"
#include "asset/asset_registry.h"
#include "asset/res/prefab_asset.h"
#include "engine/world_runtime.h"
#include "resource/directory_provider.h"
#include "scene/components.h"
#include "scene/scene.h"
#include "scene/scene_serializer.h"

#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>

namespace {

void write_text_file(const std::filesystem::path& path, const std::string& content) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    ASSERT_TRUE(out.is_open());
    out << content;
}

} // namespace

TEST(AssetRegistryTest, RegisterLookupAndYamlRoundtrip) {
    vulcal::asset::AssetRegistry registry;
    registry.register_entry("assets\\prefabs\\enemy.vprefab", 42u, vulcal::asset::AssetType::Prefab);
    registry.register_entry("./assets/fonts/Roboto.ttf", 99u, vulcal::asset::AssetType::Font);

    const auto by_path = registry.find_by_path("assets/prefabs/enemy.vprefab");
    ASSERT_TRUE(by_path.has_value());
    EXPECT_EQ(by_path->id_, 42u);
    EXPECT_EQ(by_path->type_, vulcal::asset::AssetType::Prefab);

    const auto by_id = registry.find_by_id(99u);
    ASSERT_TRUE(by_id.has_value());
    EXPECT_EQ(by_id->path_, "assets/fonts/Roboto.ttf");

    const std::string yaml = registry.to_yaml();
    vulcal::asset::AssetRegistry loaded;
    loaded.load_from_yaml(yaml);
    EXPECT_EQ(loaded.size(), 2u);
    EXPECT_EQ(loaded.find_by_path("assets/prefabs/enemy.vprefab")->id_, 42u);
}

TEST(WorldRuntimeTest, DeferredSceneSwitchPreservesGameStateAndSpawnsPrefabScript) {
    const auto temp_dir = std::filesystem::current_path() / "_vulcal_world_runtime_test_tmp";
    std::filesystem::remove_all(temp_dir);
    std::filesystem::create_directories(temp_dir / "assets/scenes");
    std::filesystem::create_directories(temp_dir / "assets/scripts");
    std::filesystem::create_directories(temp_dir / "assets/prefabs");

    // Script for spawned prefab entity: increments GameState["spawned"] in on_create().
    write_text_file(temp_dir / "assets/scripts/spawned.lua", R"(
function on_create()
    local count = GameState.get("spawned", 0)
    GameState.set("spawned", count + 1)
end
)");

    // Build a prefab containing one entity with spawned.lua.
    {
        vulcal::scene::Scene prefab_scene;
        auto e = prefab_scene.create_entity("Bullet");
        prefab_scene.add_component<vulcal::scene::ScriptComponent>(e).script_path_ = "assets/scripts/spawned.lua";
        const auto prefab_data = vulcal::asset::PrefabAsset::from_scene(prefab_scene);
        vulcal::asset::PrefabAsset::write(temp_dir / "assets/prefabs/bullet.vprefab", prefab_data);
    }

    // Scene A script: spawns prefab on frame 1, sets score, requests switch to Scene B on frame 2.
    write_text_file(temp_dir / "assets/scripts/scene_a.lua", R"(
local frame = 0
function on_update(dt)
    frame = frame + 1
    if frame == 1 then
        local roots = scene:spawn_prefab("assets/prefabs/bullet.vprefab")
        GameState.set("root_count", #roots)
        GameState.set("score", 250)
    elseif frame == 2 then
        scene:load("assets/scenes/scene_b.vscene")
    end
end
)");

    // Scene B script: reads score into GameState["scene_b_saw_score"].
    write_text_file(temp_dir / "assets/scripts/scene_b.lua", R"(
function on_create()
    GameState.set("scene_b_saw_score", GameState.get("score", -1))
end
)");

    {
        vulcal::scene::Scene scene_a;
        auto ctrl = scene_a.create_entity("CtrlA");
        scene_a.add_component<vulcal::scene::ScriptComponent>(ctrl).script_path_ = "assets/scripts/scene_a.lua";
        vulcal::scene::SceneSerializer::serialize(scene_a, temp_dir / "assets/scenes/scene_a.vscene");
    }
    {
        vulcal::scene::Scene scene_b;
        auto ctrl = scene_b.create_entity("CtrlB");
        scene_b.add_component<vulcal::scene::ScriptComponent>(ctrl).script_path_ = "assets/scripts/scene_b.lua";
        vulcal::scene::SceneSerializer::serialize(scene_b, temp_dir / "assets/scenes/scene_b.vscene");
    }

    auto resources = std::make_shared<vulcal::resource::DirectoryProvider>(temp_dir);
    vulcal::asset::AssetManager assets;
    vulcal::asset::AssetRegistry registry;
    auto active_scene = vulcal::scene::SceneSerializer::deserialize(*resources, "assets/scenes/scene_a.vscene");

    vulcal::engine::WorldRuntime runtime;
    runtime.start(*active_scene, resources, &assets, &registry, nullptr, "assets/scenes/scene_a.vscene");

    // Frame 1: spawns prefab; prefab's script attaches at start of frame 2.
    runtime.update(*active_scene, 0.016f);
    EXPECT_EQ(runtime.flush_pending_scene(), nullptr);
    EXPECT_DOUBLE_EQ(std::get<double>(*runtime.game_state().get("root_count")), 1.0);
    EXPECT_DOUBLE_EQ(std::get<double>(*runtime.game_state().get("score")), 250.0);

    // Frame 2: spawned.lua on_create() runs; scene_a requests switch to scene_b (deferred).
    runtime.update(*active_scene, 0.016f);
    EXPECT_DOUBLE_EQ(std::get<double>(*runtime.game_state().get("spawned")), 1.0);
    EXPECT_TRUE(runtime.has_pending_scene());

    auto next_scene = runtime.flush_pending_scene();
    ASSERT_NE(next_scene, nullptr);
    active_scene = std::move(next_scene);
    EXPECT_EQ(runtime.current_scene_path(), "assets/scenes/scene_b.vscene");
    EXPECT_DOUBLE_EQ(std::get<double>(*runtime.game_state().get("scene_b_saw_score")), 250.0);

    runtime.stop(true);
    EXPECT_TRUE(runtime.game_state().empty());

    std::filesystem::remove_all(temp_dir);
}
