#include "resource/directory_provider.h"
#include "scene/scene_schema.h"
#include "scene/scene_serializer.h"
#include "scene/components.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <memory>
#include <stdexcept>
#include <string>
#include <yaml-cpp/yaml.h>

namespace {

class TemporaryDirectory {
public:
    TemporaryDirectory() {
        const auto suffix = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
        path_             = std::filesystem::temp_directory_path() / ("vulcal_asset_test_" + suffix);
        std::filesystem::create_directories(path_);
    }

    ~TemporaryDirectory() { std::filesystem::remove_all(path_); }

    const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_;
};

TEST(SceneSerializer, PersistsStableAssetIds) {
    TemporaryDirectory directory;
    vulcal::scene::Scene scene;
    auto entity             = scene.create_entity("Mesh");
    auto& mesh              = entity.add_component<vulcal::scene::MeshRendererComponent>();
    mesh.mesh_asset_id_     = vulcal::asset::MeshAssetID{ 1311768467463790320ull };
    mesh.material_asset_id_ = vulcal::asset::MaterialAssetID{ 1147797409030816545ull };

    const auto path         = directory.path() / "scene.vscene";
    vulcal::scene::SceneSerializer::serialize(scene, path);
    auto loaded      = vulcal::scene::SceneSerializer::deserialize(path);
    auto loaded_mesh = loaded->registry().view<vulcal::scene::MeshRendererComponent>();
    ASSERT_EQ(loaded_mesh.size(), 1u);
    const auto& component = loaded_mesh.get<vulcal::scene::MeshRendererComponent>(loaded_mesh.front());

    EXPECT_EQ(component.mesh_asset_id_, vulcal::asset::MeshAssetID{ 1311768467463790320ull });
    EXPECT_EQ(component.material_asset_id_, vulcal::asset::MaterialAssetID{ 1147797409030816545ull });
}

TEST(SceneSerializer, PersistsSpriteRendererComponent) {
    TemporaryDirectory directory;
    vulcal::scene::Scene scene;
    auto entity              = scene.create_entity("Sprite");
    auto& sprite             = entity.add_component<vulcal::scene::SpriteRendererComponent>();
    sprite.texture_asset_id_ = vulcal::asset::TextureAssetID{ 1311768467463790320ull };
    sprite.color_            = { 0.1f, 0.2f, 0.3f, 0.4f };
    sprite.uv_rect_          = { 0.05f, 0.1f, 0.95f, 0.9f };
    sprite.pivot_            = { 0.0f, 0.0f };
    sprite.flip_x_           = true;
    sprite.flip_y_           = false;
    sprite.sorting_order_    = -3;
    sprite.visible_          = false;

    const auto path          = directory.path() / "scene.vscene";
    vulcal::scene::SceneSerializer::serialize(scene, path);
    auto loaded     = vulcal::scene::SceneSerializer::deserialize(path);
    const auto view = loaded->registry().view<vulcal::scene::SpriteRendererComponent>();
    ASSERT_EQ(view.size(), 1u);
    const auto& component = view.get<vulcal::scene::SpriteRendererComponent>(view.front());

    EXPECT_EQ(component.texture_asset_id_, vulcal::asset::TextureAssetID{ 1311768467463790320ull });
    EXPECT_EQ(component.color_, sprite.color_);
    EXPECT_EQ(component.uv_rect_, sprite.uv_rect_);
    EXPECT_EQ(component.pivot_, sprite.pivot_);
    EXPECT_TRUE(component.flip_x_);
    EXPECT_FALSE(component.flip_y_);
    EXPECT_EQ(component.sorting_order_, -3);
    EXPECT_FALSE(component.visible_);
}

TEST(SceneSerializer, ReadsVersionOneLightAndPreservesItsWireFormat) {
    using namespace vulcal::scene;
    TemporaryDirectory directory;
    const auto path = directory.path() / "light.vscene";
    // Authored independently of the writer. Early version 1 lights have no range.
    std::ofstream(path) << R"(format_version: 1
entities:
  - id: 42
    name: Lamp
    transform:
      translation: [1, -2, 3]
      rotation: [0, 0.70710678, 0, 0.70710678]
      scale: [2, 3, 4]
    light:
      type: point
      color: [0.5, 0.75, 1]
      intensity: 150
      shadow_enabled: false
      shadow_map_size: 512
      shadow_center: [3, 2, 1]
      shadow_extent: 6
      shadow_near: 0.5
      shadow_far: 64
      shadow_depth_bias: 0.125
      shadow_normal_bias: 0.25
)";
    auto scene = SceneSerializer::deserialize(path);
    auto entity = scene->find_by_id(base::UUID{ 42 });
    ASSERT_TRUE(entity.valid());
    const auto& transform = entity.get_component<TransformComponent>();
    EXPECT_EQ(transform.translation_, glm::vec3(1, -2, 3));
    const auto expected_quat = glm::normalize(glm::quat{ 0.70710678f, 0.0f, 0.70710678f, 0.0f });
    EXPECT_NEAR(std::abs(glm::dot(transform.rotation_, expected_quat)), 1.0f, 1e-5f);
    EXPECT_EQ(transform.scale_, glm::vec3(2, 3, 4));
    auto& light = entity.get_component<LightComponent>();
    EXPECT_EQ(light.type_, LightType::Point);
    EXPECT_FLOAT_EQ(light.range_, LightComponent{}.range_);
    EXPECT_EQ(light.color_, glm::vec3(0.5f, 0.75f, 1));
    EXPECT_FLOAT_EQ(light.intensity_, 150.0f);
    EXPECT_FALSE(light.shadow_enabled_);
    EXPECT_EQ(light.shadow_map_size_, 512u);
    EXPECT_EQ(light.shadow_center_, glm::vec3(3, 2, 1));
    EXPECT_FLOAT_EQ(light.shadow_extent_, 6.0f);
    EXPECT_FLOAT_EQ(light.shadow_near_, 0.5f);
    EXPECT_FLOAT_EQ(light.shadow_far_, 64.0f);
    EXPECT_FLOAT_EQ(light.shadow_depth_bias_, 0.125f);
    EXPECT_FLOAT_EQ(light.shadow_normal_bias_, 0.25f);

    light.range_ = 23.5f;
    SceneSerializer::serialize(*scene, path);
    std::ifstream input(path);
    const auto root = YAML::Load(input);
    EXPECT_EQ(root["format_version"].as<int>(), 1);
    const auto saved = root["entities"][0];
    EXPECT_EQ(saved["light"]["type"].as<std::string>(), "point");
    EXPECT_FLOAT_EQ(saved["light"]["range"].as<float>(), 23.5f);
    EXPECT_EQ(saved["transform"]["translation"].Style(), YAML::EmitterStyle::Flow);
    auto reloaded = SceneSerializer::deserialize(path);
    auto copy = reloaded->find_by_id(base::UUID{ 42 });
    EXPECT_EQ(copy.get_component<TransformComponent>(), transform);
    EXPECT_EQ(copy.get_component<LightComponent>(), light);
}

TEST(SceneSerializer, VersionOneUnknownLightNameFallsBackButMalformedFieldsFail) {
    using namespace vulcal::scene;
    TemporaryDirectory directory;
    const auto path = directory.path() / "compat.vscene";
    Scene scene;
    auto entity = scene.create_entity("Lamp");
    entity.add_component<LightComponent>();
    SceneSerializer::serialize(scene, path);
    std::ifstream input(path);
    auto root = YAML::Load(input);
    input.close();
    auto light = root["entities"][0]["light"];
    EXPECT_EQ(light["type"].as<std::string>(), "directional");
    light["type"] = "unknown";
    std::ofstream(path) << root;
    auto loaded = SceneSerializer::deserialize(path);
    auto copy = loaded->find_by_id(entity.get_component<IDComponent>().id_);
    EXPECT_EQ(copy.get_component<LightComponent>().type_, LightType::Directional);

    light["range"] = "invalid";
    std::ofstream(path) << root;
    EXPECT_THROW(SceneSerializer::deserialize(path), std::runtime_error);
    light.remove("range");
    light.remove("intensity");
    std::ofstream(path) << root;
    EXPECT_THROW(SceneSerializer::deserialize(path), std::runtime_error);
}

TEST(SceneSerializer, RoundTripsReflectedComponentsInSandboxScene) {
    using namespace vulcal::scene;
    TemporaryDirectory directory;
    const auto source = std::filesystem::path{ VULCAL_TEST_SOURCE_DIR } / "projects/sandbox/assets/scenes/test.vscene";
    const auto path = directory.path() / "sandbox.vscene";
    auto original = SceneSerializer::deserialize(source);
    SceneSerializer::serialize(*original, path);
    auto loaded = SceneSerializer::deserialize(path);

    const auto compare = [&]<typename T>() {
        const auto view = original->registry().view<T>();
        ASSERT_GT(view.size(), 0u);
        ASSERT_EQ(loaded->registry().view<T>().size(), view.size());
        for (const auto handle: view) {
            const auto id = original->registry().get<IDComponent>(handle).id_;
            const Entity copy = loaded->find_by_id(id);
            ASSERT_TRUE(copy.valid());
            ASSERT_TRUE(copy.has_component<T>());
            EXPECT_EQ(copy.get_component<T>(), original->registry().get<T>(handle));
        }
    };
    compare.operator()<TransformComponent>();
    compare.operator()<MeshRendererComponent>();
    compare.operator()<SpriteRendererComponent>();
    compare.operator()<CameraComponent>();
    compare.operator()<LightComponent>();
    compare.operator()<EnvironmentComponent>();
}

TEST(SceneSerializer, UsesProjectSchemaForNonCopyableComponentsAndCustomEnums) {
    using namespace vulcal::scene;
    enum class State { Waiting, Running };
    struct Timer {
        State state_ = State::Waiting;
        float seconds_ = 0.0f;
        std::unique_ptr<int> cache_;
    };

    SceneSchema schema;
    schema.registry().type<State>("game.timer_state").value("waiting", State::Waiting).value("running", State::Running);
    schema.component<Timer>("game.timer", "timer")
            .property("state", &Timer::state_)
            .property("seconds", &Timer::seconds_)
            .property("cache", &Timer::cache_, vulcal::reflect::Transient{});
    EXPECT_EQ(scene_schema().registry().find<Timer>(), nullptr);

    TemporaryDirectory directory;
    const auto path = directory.path() / "custom.vscene";
    Scene scene;
    auto entity = scene.create_entity("Clock");
    auto& timer = entity.add_component<Timer>();
    timer.state_ = State::Running;
    timer.seconds_ = 2.5f;
    timer.cache_ = std::make_unique<int>(42);
    scene.create_entity("No timer");
    SceneSerializer::serialize(scene, path, schema);
    auto loaded = SceneSerializer::deserialize(path, schema);
    ASSERT_EQ(loaded->registry().view<Timer>().size(), 1u);
    const auto copy = loaded->find_by_id(entity.get_component<IDComponent>().id_);
    ASSERT_TRUE(copy.has_component<Timer>());
    const auto& restored = copy.get_component<Timer>();
    EXPECT_EQ(restored.state_, State::Running);
    EXPECT_FLOAT_EQ(restored.seconds_, 2.5f);
    EXPECT_EQ(restored.cache_, nullptr);
    ASSERT_NE(timer.cache_, nullptr);
    EXPECT_EQ(*timer.cache_, 42);
}

TEST(SceneSerializer, RejectsAmbiguousComponentKeysBeforeRegisteringTheType) {
    using namespace vulcal::scene;
    struct Custom { float value_; };
    SceneSchema schema;
    for (const auto* key: { "", "id", "name", "light" }) {
        EXPECT_THROW(schema.component<Custom>("game.custom", key), std::invalid_argument);
        EXPECT_EQ(schema.registry().find<Custom>(), nullptr);
    }
    schema.component<Custom>("game.custom", "custom").property("value", &Custom::value_);
    EXPECT_NE(schema.registry().find<Custom>(), nullptr);
}

TEST(SceneSerializer, VersionOneRequiresTransformAndDefaultsOnlyOptionalEnvironmentFields) {
    using namespace vulcal::scene;
    TemporaryDirectory directory;
    const auto path = directory.path() / "environment.vscene";
    Scene scene;
    auto entity = scene.create_entity("Environment");
    entity.add_component<CameraComponent>();
    SceneSerializer::serialize(scene, path);
    std::ifstream input(path);
    auto root = YAML::Load(input);
    input.close();
    auto data = root["entities"][0];
    EXPECT_EQ(data["camera"]["projection"].as<std::string>(), "perspective");
    data["camera"]["projection"] = "unknown";
    data["environment"] = YAML::Load("{ambient_color: [1, 0, 0], clear_color: [0, 1, 0, 1]}");
    std::ofstream(path) << root;
    auto loaded = SceneSerializer::deserialize(path);
    const auto copy = loaded->find_by_id(entity.get_component<IDComponent>().id_);
    EXPECT_EQ(copy.get_component<CameraComponent>().projection_type_, CameraComponent::ProjectionType::Orthographic);
    EnvironmentComponent expected;
    expected.ambient_color_ = { 1, 0, 0 };
    expected.clear_color_ = { 0, 1, 0, 1 };
    EXPECT_EQ(copy.get_component<EnvironmentComponent>(), expected);

    data["environment"]["exposure"] = "not a number";
    std::ofstream(path) << root;
    EXPECT_THROW(SceneSerializer::deserialize(path), std::runtime_error);
    data.remove("environment");
    data.remove("transform");
    std::ofstream(path) << root;
    EXPECT_THROW(SceneSerializer::deserialize(path), std::runtime_error);
}

TEST(SceneSerializer, PersistsScriptComponentPath) {
    TemporaryDirectory directory;
    vulcal::scene::Scene scene;
    auto entity                                                          = scene.create_entity("Scripted");
    entity.add_component<vulcal::scene::ScriptComponent>().script_path_ = "Assets/Scripts/player.lua";

    const auto path                                                      = directory.path() / "scene.vscene";
    vulcal::scene::SceneSerializer::serialize(scene, path);
    auto loaded     = vulcal::scene::SceneSerializer::deserialize(path);
    const auto view = loaded->registry().view<vulcal::scene::ScriptComponent>();
    ASSERT_EQ(view.size(), 1u);
    EXPECT_EQ(view.get<vulcal::scene::ScriptComponent>(view.front()).script_path_, "Assets/Scripts/player.lua");
}

TEST(SceneSerializer, RejectsLegacySceneSchema) {
    TemporaryDirectory directory;
    const auto path = directory.path() / "legacy.vscene";
    {
        std::ofstream output(path);
        output << "format_version: 1\n"
                  "entities:\n"
                  "  - id: 1\n"
                  "    name: Mesh\n"
                  "    transform:\n"
                  "      translation: [0, 0, 0]\n"
                  "      rotation: [0, 0, 0, 1]\n"
                  "      scale: [1, 1, 1]\n"
                  "    mesh_renderer:\n"
                  "      mesh: 17\n"
                  "      material: 29\n"
                  "      visible: true\n";
    }

    EXPECT_THROW(vulcal::scene::SceneSerializer::deserialize(path), std::runtime_error);
}

TEST(SceneSerializer, RejectsUnsupportedFormatVersion) {
    TemporaryDirectory directory;
    const auto path = directory.path() / "future.vscene";
    {
        std::ofstream output(path);
        output << "format_version: 2\n"
                  "entities: []\n";
    }

    EXPECT_THROW(vulcal::scene::SceneSerializer::deserialize(path), std::runtime_error);
}

TEST(SceneSerializer, LoadsSceneFromDirectoryProvider) {
    TemporaryDirectory directory;
    vulcal::scene::Scene scene;
    scene.create_entity("Provider Scene");
    const auto path = directory.path() / "provider.vscene";
    vulcal::scene::SceneSerializer::serialize(scene, path);

    const vulcal::resource::DirectoryProvider resources(directory.path());
    auto loaded = vulcal::scene::SceneSerializer::deserialize(resources, "provider.vscene");
    ASSERT_EQ(loaded->registry().view<vulcal::scene::TagComponent>().size(), 1u);
    EXPECT_EQ(loaded->registry().get<vulcal::scene::TagComponent>(
                      loaded->registry().view<vulcal::scene::TagComponent>().front())
                      .name_,
              "Provider Scene");
}

} // namespace
