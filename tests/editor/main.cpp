#include "vulcal_editor/editor_camera.h"
#include "vulcal_editor/core/editor_session.h"
#include "vulcal_editor/project/project.h"
#include "vulcal_editor/project/project_session.h"

#include "asset/asset_manager.h"
#include "base/path_utils.h"

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <memory>
#include <stdexcept>
#include <string>

namespace {

std::filesystem::path temporary_directory() {
    const auto suffix = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    return std::filesystem::temp_directory_path() / ("vulcal_editor_test_" + suffix);
}

TEST(EditorSession, StartsWithoutSceneAndRejectsEntityCreation) {
    editor::EditorSession context;
    EXPECT_FALSE(context.has_scene());
    EXPECT_FALSE(context.selected_entity());
    EXPECT_THROW(context.document().create_entity(), std::logic_error);
}

TEST(EditorSession, SceneRevisionTracksCommittedEditsWithoutCountingNoOps) {
    editor::EditorSession context;
    context.document().new_scene();
    const auto initial = context.document().scene_revision();
    const auto entity = context.document().create_entity();
    EXPECT_EQ(context.document().scene_revision(), initial + 1);

    context.select({});
    context.document().set_component(entity, vulcal::scene::TagComponent{});
    context.document().remove_component<vulcal::scene::ScriptComponent>(entity);
    EXPECT_EQ(context.document().scene_revision(), initial + 1);

    context.document().set_component(entity, vulcal::scene::TagComponent{ .name_ = "Changed" });
    context.document().add_component<vulcal::scene::ScriptComponent>(entity);
    context.document().remove_component<vulcal::scene::ScriptComponent>(entity);
    EXPECT_EQ(context.document().scene_revision(), initial + 4);

    context.begin_play();
    EXPECT_THROW(context.document().set_component(entity, vulcal::scene::TagComponent{ .name_ = "Blocked" }), std::logic_error);
    context.end_play();
    EXPECT_EQ(context.document().scene_revision(), initial + 4);
    EXPECT_EQ(entity.get_component<vulcal::scene::TagComponent>().name_, "Changed");

    context.document().destroy_entity(entity);
    EXPECT_EQ(context.document().scene_revision(), initial + 5);
}

TEST(EditorSession, DuplicateCopiesComponentsWithoutTakingOverThePrimaryCamera) {
    using namespace vulcal::scene;
    editor::EditorSession context;
    context.document().set_scene(std::make_unique<Scene>());
    const auto source = context.document().create_entity();
    source.add_component<MeshRendererComponent>(MeshRendererComponent{
        .mesh_asset_id_ = vulcal::asset::MeshAssetID{ 123 },
        .material_asset_id_ = vulcal::asset::MaterialAssetID{ 456 },
    });
    source.add_component<SpriteRendererComponent>(SpriteRendererComponent{ .texture_asset_id_ = vulcal::asset::TextureAssetID{ 789 } });
    source.add_component<LightComponent>(LightComponent{ .type_ = LightType::Point, .intensity_ = 2.0f });
    source.add_component<ScriptComponent>(ScriptComponent{ .script_path_ = "assets/behavior.lua" });
    auto camera = CameraComponent{ .projection_type_ = CameraComponent::ProjectionType::Orthographic, .orthographic_far_ = 50.0f };
    source.add_component<CameraComponent>(camera);

    const auto revision = context.document().scene_revision();
    context.document().duplicate_entity(context.selected_entity());
    const auto copy = context.selected_entity();
    ASSERT_TRUE(copy);
    ASSERT_NE(copy, source);
    EXPECT_EQ(copy.get_component<MeshRendererComponent>(), source.get_component<MeshRendererComponent>());
    EXPECT_EQ(copy.get_component<SpriteRendererComponent>(), source.get_component<SpriteRendererComponent>());
    EXPECT_EQ(copy.get_component<LightComponent>(), source.get_component<LightComponent>());
    EXPECT_EQ(copy.get_component<ScriptComponent>(), source.get_component<ScriptComponent>());
    camera.primary_ = false;
    EXPECT_EQ(copy.get_component<CameraComponent>(), camera);
    EXPECT_TRUE(source.get_component<CameraComponent>().primary_);
    EXPECT_EQ(context.document().scene_revision(), revision + 1);
}

TEST(EditorSession, InspectorSchemaIsUsedForSaveAsSaveOpenAndProjectRestore) {
    struct Health {
        float current_ = 100.0f;
        bool operator==(const Health&) const = default;
    };
    const auto directory = temporary_directory();
    std::filesystem::create_directories(directory);
    editor::EditorSession context;
    context.schema().component<Health>("test.health", "health").property("current", &Health::current_);
    vulcal::asset::AssetManager assets;
    editor::ProjectSession projects(context, assets);
    projects.create(directory, "Demo");
    const auto entity = context.document().create_entity();
    const auto id = entity.get_component<vulcal::scene::IDComponent>().id_;
    context.document().add_component<Health>(entity);
    const auto path = directory / "assets" / "test.vscene";
    context.document().save_scene_as(path);
    const auto& binding = context.schema().binding(typeid(Health));
    context.document().edit_component(entity, binding, [](vulcal::reflect::ValueRef draft) {
        draft.set(Health{ 50.0f });
        return false;
    });
    EXPECT_FALSE(context.document().scene_dirty());
    EXPECT_FLOAT_EQ(entity.get_component<Health>().current_, 100.0f);
    context.document().open_scene(path);
    const auto restored = context.scene().find_by_id(id);
    ASSERT_TRUE(restored.has_component<Health>());
    context.document().edit_component(restored, binding, [](vulcal::reflect::ValueRef draft) {
        draft.set(Health{ 25.0f });
        return true;
    });
    EXPECT_TRUE(context.document().scene_dirty());
    EXPECT_EQ(context.document().save_scene(), editor::SceneDocument::SaveResult::Saved);
    projects.open(directory / "Demo.vproj");
    const auto copy = context.scene().find_by_id(id);
    ASSERT_TRUE(copy.has_component<Health>());
    EXPECT_FLOAT_EQ(copy.get_component<Health>().current_, 25.0f);
    std::filesystem::remove_all(directory);
}

TEST(EditorSession, ProjectComponentsFollowDuplicationAndAreIsolatedDuringPlay) {
    struct Stats { int score_ = 0; };
    editor::EditorSession context;
    context.schema().component<Stats>("game.stats", "stats").property("score", &Stats::score_);
    context.document().set_scene(std::make_unique<vulcal::scene::Scene>());
    const auto original = context.document().create_entity();
    original.add_component<Stats>().score_ = 12;
    context.document().duplicate_entity(context.selected_entity());
    const auto copy = context.selected_entity();
    ASSERT_TRUE(copy.has_component<Stats>());
    EXPECT_EQ(copy.get_component<Stats>().score_, 12);
    copy.get_component<Stats>().score_ = 20;
    const auto revision = context.document().scene_revision();
    context.begin_play();
    const auto runtime = context.selected_entity();
    ASSERT_TRUE(runtime.has_component<Stats>());
    EXPECT_EQ(runtime.get_component<Stats>().score_, 20);
    runtime.get_component<Stats>().score_ = 99;
    context.end_play();
    EXPECT_EQ(context.selected_entity(), copy);
    EXPECT_EQ(copy.get_component<Stats>().score_, 20);
    EXPECT_EQ(original.get_component<Stats>().score_, 12);
    EXPECT_EQ(context.document().scene_revision(), revision);
}

TEST(EditorSession, MoveOnlyComponentCannotSilentlyDisappearFromCopies) {
    struct Cache { std::unique_ptr<int> data_; };
    editor::EditorSession context;
    context.schema().component<Cache>("game.cache", "cache");
    context.document().set_scene(std::make_unique<vulcal::scene::Scene>());
    const auto original = context.document().create_entity();
    original.add_component<Cache>().data_ = std::make_unique<int>(11);
    const auto revision = context.document().scene_revision();
    try {
        context.document().duplicate_entity(context.selected_entity());
        FAIL() << "Duplicating a non-copyable component should fail";
    } catch (const std::logic_error& error) {
        EXPECT_NE(std::string(error.what()).find("'cache'"), std::string::npos);
    }
    EXPECT_EQ(context.scene().registry().view<vulcal::scene::IDComponent>().size(), 1u);
    EXPECT_THROW(context.begin_play(), std::logic_error);
    EXPECT_FALSE(context.playing());
    EXPECT_EQ(context.selected_entity(), original);
    EXPECT_EQ(*original.get_component<Cache>().data_, 11);
    EXPECT_EQ(context.document().scene_revision(), revision);
}

TEST(EditorSession, DuplicateRejectsEnvironmentWithoutChangingTheScene) {
    using namespace vulcal::scene;
    editor::EditorSession context;
    context.document().set_scene(std::make_unique<Scene>());
    const auto source = context.document().create_entity();
    context.document().add_component<EnvironmentComponent>(source);
    const auto revision = context.document().scene_revision();

    EXPECT_THROW(context.document().duplicate_entity(context.selected_entity()), std::logic_error);
    EXPECT_EQ(context.selected_entity(), source);
    EXPECT_EQ(context.document().scene_revision(), revision);
    EXPECT_EQ(context.scene().registry().view<TagComponent>().size(), 1u);
}

TEST(EditorSession, SceneReplacementClearsSelectionBeforeOldSceneIsDestroyed) {
    editor::EditorSession context;
    context.document().set_scene(std::make_unique<vulcal::scene::Scene>());
    context.document().create_entity();
    auto replacement = std::make_unique<vulcal::scene::Scene>();
    replacement->create_entity("Replacement");
    context.document().set_scene(std::move(replacement));
    EXPECT_FALSE(context.selected_entity());
    EXPECT_EQ(context.scene().registry().view<vulcal::scene::TagComponent>().size(), 1u);
}

TEST(EditorSession, RejectsSelectionFromAnotherScene) {
    editor::EditorSession context;
    vulcal::scene::Scene other;
    EXPECT_THROW(context.select(other.create_entity()), std::invalid_argument);
    EXPECT_FALSE(context.selected_entity());
}

TEST(EditorSession, DeletingSelectedEntityClearsSelection) {
    editor::EditorSession context;
    context.document().set_scene(std::make_unique<vulcal::scene::Scene>());
    auto selected = context.document().create_entity();
    context.document().destroy_entity(selected);
    EXPECT_FALSE(selected);
    EXPECT_FALSE(context.selected_entity());
}

TEST(EditorSession, DeletingOtherEntityPreservesSelection) {
    editor::EditorSession context;
    context.document().set_scene(std::make_unique<vulcal::scene::Scene>());
    auto other = context.document().create_entity();
    auto selected = context.document().create_entity();
    context.document().destroy_entity(other);
    EXPECT_EQ(context.selected_entity(), selected);
}

TEST(EditorSession, ExternalDeletionDoesNotSelectRecycledHandle) {
    editor::EditorSession context;
    context.document().set_scene(std::make_unique<vulcal::scene::Scene>());
    auto selected = context.document().create_entity();
    context.scene().destroy_entity(selected);
    context.scene().create_entity("New entity");
    EXPECT_FALSE(context.selected_entity());
}

TEST(EditorSession, NullSceneReplacementPreservesExistingSceneAndSelection) {
    editor::EditorSession context;
    context.document().set_scene(std::make_unique<vulcal::scene::Scene>());
    auto selected = context.document().create_entity();
    EXPECT_THROW(context.document().set_scene(nullptr), std::invalid_argument);
    EXPECT_EQ(context.selected_entity(), selected);
}

TEST(EditorSession, NewSceneCreatesDefaultSceneAndClearsSelection) {
    editor::EditorSession context;
    context.document().set_scene(std::make_unique<vulcal::scene::Scene>());
    context.document().create_entity();
    context.document().new_scene();
    EXPECT_FALSE(context.selected_entity());
    EXPECT_EQ(context.scene().registry().view<vulcal::scene::TagComponent>().size(), 3u);
}

TEST(EditorSession, SaveWithoutPathRequestsSaveAs) {
    editor::EditorSession context;
    context.document().new_scene();
    EXPECT_FALSE(context.document().scene_dirty());
    context.document().create_entity();
    EXPECT_EQ(context.document().save_scene(), editor::SceneDocument::SaveResult::NeedsPath);
    EXPECT_TRUE(context.document().scene_dirty());
}

TEST(EditorSession, SceneDirtyTracksSuccessfulWritesAndDocumentReplacement) {
    const auto directory = temporary_directory();
    std::filesystem::create_directories(directory);
    const auto scene = directory / "level.vscene";

    editor::EditorSession context;
    context.document().new_scene();
    const auto entity = context.document().create_entity();
    ASSERT_TRUE(context.document().scene_dirty());
    EXPECT_THROW(context.document().save_scene_as(directory / "missing" / "level.vscene"), std::runtime_error);
    EXPECT_TRUE(context.document().scene_dirty());
    context.document().save_scene_as(scene);
    EXPECT_FALSE(context.document().scene_dirty());

    context.document().set_component(entity, vulcal::scene::TagComponent{ .name_ = "Changed" });
    ASSERT_TRUE(context.document().scene_dirty());
    context.begin_play();
    context.end_play();
    EXPECT_TRUE(context.document().scene_dirty());
    EXPECT_THROW(context.document().open_scene(directory / "missing.vscene"), std::runtime_error);
    EXPECT_TRUE(context.document().scene_dirty());
    const auto backup = directory / "backup.vscene";
    std::filesystem::rename(scene, backup);
    std::filesystem::create_directory(scene);
    EXPECT_THROW(context.document().save_scene(), std::runtime_error);
    EXPECT_TRUE(context.document().scene_dirty());
    std::filesystem::remove(scene);
    std::filesystem::rename(backup, scene);
    EXPECT_EQ(context.document().save_scene(), editor::SceneDocument::SaveResult::Saved);
    EXPECT_FALSE(context.document().scene_dirty());

    context.document().create_entity();
    ASSERT_TRUE(context.document().scene_dirty());
    context.document().open_scene(scene);
    EXPECT_FALSE(context.document().scene_dirty());
    context.document().create_entity();
    context.document().new_scene();
    EXPECT_FALSE(context.document().scene_dirty());

    std::filesystem::remove_all(directory);
}

TEST(EditorSession, SaveAsAddsSceneExtensionAndRemembersPath) {
    const auto directory = temporary_directory();
    std::filesystem::create_directories(directory);

    editor::EditorSession context;
    context.document().new_scene();
    context.document().save_scene_as(directory / "level");

    EXPECT_TRUE(std::filesystem::exists(directory / "level.vscene"));
    EXPECT_EQ(context.document().scene_dialog_directory(), directory);
    EXPECT_EQ(context.document().suggested_scene_name(), std::filesystem::path{ "level.vscene" });
    EXPECT_EQ(context.document().save_scene(), editor::SceneDocument::SaveResult::Saved);

    std::filesystem::remove_all(directory);
}

TEST(EditorSession, CreateProjectStartsDefaultScene) {
    const auto directory = temporary_directory();
    std::filesystem::create_directories(directory);

    editor::EditorSession context;
    vulcal::asset::AssetManager assets;
    editor::ProjectSession projects(context, assets);
    context.document().new_scene();
    context.document().create_entity();
    ASSERT_TRUE(context.document().scene_dirty());
    projects.create(directory, "Demo");

    EXPECT_FALSE(context.document().scene_dirty());
    EXPECT_TRUE(std::filesystem::exists(directory / "Demo.vproj"));
    EXPECT_TRUE(std::filesystem::is_directory(directory / "assets"));
    EXPECT_TRUE(std::filesystem::is_directory(directory / ".vulcal_engine"));
    EXPECT_TRUE(std::filesystem::is_directory(directory / "build"));
    EXPECT_EQ(context.scene().registry().view<vulcal::scene::TagComponent>().size(), 3u);

    std::filesystem::remove_all(directory);
}

TEST(EditorSession, OpenProjectStartsDefaultScene) {
    const auto directory = temporary_directory();
    std::filesystem::create_directories(directory);
    {
        editor::ProjectManager creator;
        creator.create_project(directory, "Demo");
    }

    editor::EditorSession context;
    vulcal::asset::AssetManager assets;
    editor::ProjectSession projects(context, assets);
    projects.open(directory / "Demo.vproj");

    EXPECT_EQ(context.scene().registry().view<vulcal::scene::TagComponent>().size(), 3u);

    std::filesystem::remove_all(directory);
}

TEST(ProjectInfo, RoundTripsLastEditedScene) {
    const auto directory = temporary_directory();
    std::filesystem::create_directories(directory);

    editor::ProjectInfo info;
    info.name              = "Demo";
    info.description       = "Description";
    info.author            = "Author";
    info.assets_path       = "assets";
    info.last_edited_scene = "assets/scenes/level.vscene";
    ASSERT_TRUE(editor::save_project_info(directory / "Demo.vproj", info));

    editor::ProjectInfo loaded;
    ASSERT_TRUE(editor::load_project_info(directory / "Demo.vproj", loaded));
    EXPECT_EQ(loaded.last_edited_scene, info.last_edited_scene);

    std::filesystem::remove_all(directory);
}

TEST(ProjectInfo, RoundTripsBuildInfoAndKeepsItOptionalForOlderProjects) {
    const auto directory = temporary_directory();
    std::filesystem::create_directories(directory);

    editor::ProjectInfo info;
    info.name = "Demo";
    info.assets_path = "assets";
    info.build_info = editor::BuildInfo{
        .open_scene = "assets/scenes/main.vscene",
        .build_dir = std::filesystem::absolute(directory / "release"),
    };
    ASSERT_TRUE(editor::save_project_info(directory / "Demo.vproj", info));

    editor::ProjectInfo loaded;
    ASSERT_TRUE(editor::load_project_info(directory / "Demo.vproj", loaded));
    ASSERT_TRUE(loaded.build_info.has_value());
    EXPECT_EQ(loaded.build_info->open_scene, info.build_info->open_scene);
    EXPECT_EQ(loaded.build_info->build_dir, info.build_info->build_dir);

    {
        std::ofstream old_project(directory / "Old.vproj");
        old_project << "name: Old\ndescription: ''\nauthor: ''\nassets_path: assets\nlast_edited_scene: ''\n";
    }
    editor::ProjectInfo old_info;
    ASSERT_TRUE(editor::load_project_info(directory / "Old.vproj", old_info));
    EXPECT_FALSE(old_info.build_info.has_value());

    std::filesystem::remove_all(directory);
}

TEST(ProjectInfo, RoundTripsUtf8BuildPathsAndProjectFilename) {
    const auto directory = temporary_directory();
    std::filesystem::create_directories(directory);
    editor::ProjectInfo info;
    info.name = "Unicode";
    info.assets_path = std::filesystem::path{ u8"\u8d44\u6e90" };
    info.last_edited_scene = info.assets_path / std::filesystem::path{ u8"\u5f00\u573a.vscene" };
    info.build_info = editor::BuildInfo{
        .open_scene = info.last_edited_scene,
        .build_dir = directory / std::filesystem::path{ u8"\u53d1\u5e03_\U0001f680" },
    };
    const auto project_file = directory / std::filesystem::path{ u8"\u6e38\u620f.vproj" };
    ASSERT_TRUE(editor::save_project_info(project_file, info));
    std::ifstream input(project_file);
    const auto yaml = YAML::Load(input);
    input.close();
    const auto expected_utf8 = base::path_to_utf8(info.build_info->build_dir);
    EXPECT_EQ(yaml["build_info"]["build_dir"].as<std::string>(), expected_utf8);

    editor::ProjectInfo loaded;
    ASSERT_TRUE(editor::load_project_info(project_file, loaded));
    ASSERT_TRUE(loaded.build_info);
    EXPECT_EQ(loaded.assets_path, info.assets_path);
    EXPECT_EQ(loaded.last_edited_scene, info.last_edited_scene);
    EXPECT_EQ(loaded.build_info->open_scene, info.build_info->open_scene);
    EXPECT_EQ(loaded.build_info->build_dir, info.build_info->build_dir);
    std::filesystem::remove_all(directory);
}

TEST(ProjectManager, ResolvesConfiguredBuildDirectoryOrProjectDefault) {
    const auto directory = temporary_directory();
    std::filesystem::create_directories(directory);

    editor::ProjectManager project;
    project.create_project(directory, "Demo");
    EXPECT_EQ(project.current_build_dir(), directory / "build");

    project.set_build_info(editor::BuildInfo{
        .open_scene = "assets/scenes/main.vscene",
        .build_dir = std::filesystem::absolute(directory / "release"),
    });
    EXPECT_EQ(project.current_build_dir(), std::filesystem::absolute(directory / "release"));

    std::filesystem::remove_all(directory);
}

TEST(EditorSession, SaveSceneRecordsRelativeLastEditedScene) {
    const auto directory = temporary_directory();
    std::filesystem::create_directories(directory);

    editor::EditorSession context;
    vulcal::asset::AssetManager assets;
    editor::ProjectSession projects(context, assets);
    projects.create(directory, "Demo");
    const auto scene_file = directory / "assets" / "scenes" / "level.vscene";
    std::filesystem::create_directories(scene_file.parent_path());
    context.document().save_scene_as(scene_file);

    editor::ProjectInfo info;
    ASSERT_TRUE(editor::load_project_info(directory / "Demo.vproj", info));
    EXPECT_EQ(info.last_edited_scene, std::filesystem::path{ "assets/scenes/level.vscene" });

    std::filesystem::remove_all(directory);
}

TEST(EditorSession, RejectsSavingSceneOutsideProject) {
    const auto directory = temporary_directory();
    std::filesystem::create_directories(directory);

    editor::EditorSession context;
    vulcal::asset::AssetManager assets;
    editor::ProjectSession projects(context, assets);
    projects.create(directory, "Demo");
    const auto outside = directory.parent_path() / (directory.filename().string() + "_outside.vscene");

    EXPECT_THROW(context.document().save_scene_as(outside), std::invalid_argument);
    EXPECT_FALSE(std::filesystem::exists(outside));

    std::filesystem::remove_all(directory);
}

TEST(EditorSession, RejectsOpeningSceneOutsideProject) {
    const auto directory = temporary_directory();
    std::filesystem::create_directories(directory);

    editor::EditorSession context;
    vulcal::asset::AssetManager assets;
    editor::ProjectSession projects(context, assets);
    projects.create(directory, "Demo");
    const auto outside = directory.parent_path() / (directory.filename().string() + "_outside.vscene");

    EXPECT_THROW(context.document().open_scene(outside), std::invalid_argument);

    std::filesystem::remove_all(directory);
}

TEST(EditorSession, RejectsAssetsPathOutsideProject) {
    const auto directory = temporary_directory();
    std::filesystem::create_directories(directory);
    {
        editor::ProjectManager creator;
        creator.create_project(directory, "Demo");
    }

    editor::ProjectInfo info;
    ASSERT_TRUE(editor::load_project_info(directory / "Demo.vproj", info));
    info.assets_path = "../assets";
    ASSERT_TRUE(editor::save_project_info(directory / "Demo.vproj", info));

    editor::EditorSession context;
    vulcal::asset::AssetManager assets;
    editor::ProjectSession projects(context, assets);
    EXPECT_THROW(projects.open(directory / "Demo.vproj"), std::runtime_error);

    std::filesystem::remove_all(directory);
}

TEST(EditorSession, OpenProjectIgnoresLastEditedSceneOutsideProject) {
    const auto directory = temporary_directory();
    std::filesystem::create_directories(directory);
    {
        editor::ProjectManager creator;
        creator.create_project(directory, "Demo");
    }

    editor::ProjectInfo info;
    ASSERT_TRUE(editor::load_project_info(directory / "Demo.vproj", info));
    info.last_edited_scene = "../escape.vscene";
    ASSERT_TRUE(editor::save_project_info(directory / "Demo.vproj", info));

    editor::EditorSession context;
    vulcal::asset::AssetManager assets;
    editor::ProjectSession projects(context, assets);
    projects.open(directory / "Demo.vproj");

    EXPECT_EQ(context.scene().registry().view<vulcal::scene::TagComponent>().size(), 3u);
    EXPECT_EQ(context.document().suggested_scene_name(), std::filesystem::path{ "Untitled.vscene" });

    std::filesystem::remove_all(directory);
}

TEST(EditorSession, OpenProjectRestoresLastEditedScene) {
    const auto directory = temporary_directory();
    std::filesystem::create_directories(directory);
    {
        editor::EditorSession creator;
        vulcal::asset::AssetManager creator_assets;
        editor::ProjectSession creator_projects(creator, creator_assets);
        creator_projects.create(directory, "Demo");
        creator.document().create_entity().get_component<vulcal::scene::TagComponent>().name_ = "Marker";
        const auto scene_file                                                      = directory / "assets" / "scenes" / "level.vscene";
        std::filesystem::create_directories(scene_file.parent_path());
        creator.document().save_scene_as(scene_file);
    }

    editor::EditorSession context;
    vulcal::asset::AssetManager assets;
    editor::ProjectSession projects(context, assets);
    projects.open(directory / "Demo.vproj");

    EXPECT_EQ(context.document().scene_dialog_directory(), directory / "assets" / "scenes");
    EXPECT_EQ(context.document().suggested_scene_name(), std::filesystem::path{ "level.vscene" });
    bool found = false;
    for (const auto entity: context.scene().registry().view<vulcal::scene::TagComponent>()) {
        found |= context.scene().registry().get<vulcal::scene::TagComponent>(entity).name_ == "Marker";
    }
    EXPECT_TRUE(found);

    std::filesystem::remove_all(directory);
}

TEST(EditorSession, OpenProjectFallsBackToDefaultSceneWhenLastEditedSceneIsMissing) {
    const auto directory = temporary_directory();
    std::filesystem::create_directories(directory);
    const auto scene_file = directory / "level.vscene";
    {
        editor::EditorSession creator;
        vulcal::asset::AssetManager creator_assets;
        editor::ProjectSession creator_projects(creator, creator_assets);
        creator_projects.create(directory, "Demo");
        creator.document().save_scene_as(scene_file);
    }
    std::filesystem::remove(scene_file);

    editor::EditorSession context;
    vulcal::asset::AssetManager assets;
    editor::ProjectSession projects(context, assets);
    projects.open(directory / "Demo.vproj");

    EXPECT_EQ(context.scene().registry().view<vulcal::scene::TagComponent>().size(), 3u);
    EXPECT_EQ(context.document().suggested_scene_name(), std::filesystem::path{ "Untitled.vscene" });

    std::filesystem::remove_all(directory);
}

TEST(EditorSession, FailedProjectOpenPreservesPreviousProjectAndScene) {
    const auto directory = temporary_directory();
    const auto previous  = directory / "previous";
    const auto broken    = directory / "broken";
    std::filesystem::create_directories(previous);
    std::filesystem::create_directories(broken);
    {
        editor::ProjectManager creator;
        creator.create_project(broken, "Broken");
    }
    std::filesystem::remove(broken / "build");
    std::ofstream(broken / "build").put('x');

    editor::EditorSession context;
    vulcal::asset::AssetManager assets;
    editor::ProjectSession projects(context, assets);
    projects.create(previous, "Previous");
    const auto selected = context.document().create_entity();
    const auto* scene   = &context.scene();
    const auto revision = context.document().scene_revision();

    EXPECT_THROW(projects.open(broken / "Broken.vproj"), std::filesystem::filesystem_error);
    EXPECT_EQ(context.assets_directory(), previous / "assets");
    EXPECT_EQ(context.library_directory(), previous / ".vulcal_engine");
    EXPECT_EQ(&context.scene(), scene);
    EXPECT_EQ(context.selected_entity(), selected);
    EXPECT_EQ(context.document().scene_revision(), revision);

    std::filesystem::remove_all(directory);
}

TEST(EditorCamera, MovementIsIndependentOfFrameRate) {
    editor::EditorCamera whole;
    editor::EditorCamera split;
    const editor::EditorCamera::Input input{ .movement = { 0.0f, 0.0f, 1.0f } };
    whole.update(input, 1.0f);
    for (int i = 0; i < 100; ++i) split.update(input, 0.01f);
    EXPECT_LT(glm::length(whole.data(1.0f).position_ - split.data(1.0f).position_), 1e-3f);
}

TEST(EditorCamera, DiagonalMovementHasTheSameSpeedAsForwardMovement) {
    editor::EditorCamera forward;
    editor::EditorCamera diagonal;
    const auto origin = forward.data(1.0f).position_;
    forward.update({ .movement = { 0.0f, 0.0f, 1.0f } }, 1.0f);
    diagonal.update({ .movement = { 1.0f, 1.0f, 1.0f } }, 1.0f);
    EXPECT_NEAR(glm::length(forward.data(1.0f).position_ - origin), forward.speed(), 1e-4f);
    EXPECT_NEAR(glm::length(diagonal.data(1.0f).position_ - origin), forward.speed(), 1e-4f);
}

TEST(EditorCamera, VerticalMovementUsesWorldUp) {
    editor::EditorCamera camera;
    const auto origin = camera.data(1.0f).position_;
    camera.update({ .movement = { 0.0f, 1.0f, 0.0f } }, 1.0f);
    const auto delta = camera.data(1.0f).position_ - origin;
    EXPECT_NEAR(delta.x, 0.0f, 1e-4f);
    EXPECT_NEAR(delta.z, 0.0f, 1e-4f);
    EXPECT_NEAR(delta.y, camera.speed(), 1e-4f);
}

TEST(EditorCamera, WheelChangesSpeedWithinFinitePositiveBounds) {
    editor::EditorCamera camera;
    const float initial = camera.speed();
    camera.update({ .wheel = 1.0f }, 0.0f);
    EXPECT_GT(camera.speed(), initial);
    camera.update({ .wheel = -1.0f }, 0.0f);
    EXPECT_NEAR(camera.speed(), initial, 1e-4f);
    for (int i = 0; i < 100; ++i) camera.update({ .wheel = -100.0f }, 0.0f);
    EXPECT_TRUE(std::isfinite(camera.speed()));
    EXPECT_GT(camera.speed(), 0.0f);
    for (int i = 0; i < 100; ++i) camera.update({ .wheel = 100.0f }, 0.0f);
    EXPECT_TRUE(std::isfinite(camera.speed()));
    EXPECT_LT(camera.speed(), 10000.0f);
}

TEST(EditorCamera, NavigationPreferencesKeepTemporarySpeedSeparateAndInvertOnlyVerticalLook) {
    editor::EditorCamera camera;
    editor::CameraPreferences prefs{ .move_speed_ = 10, .mouse_sensitivity_ = 0.3f, .scroll_multiplier_ = 2 };
    camera.configure(prefs);
    EXPECT_FLOAT_EQ(camera.speed(), 10);
    camera.update({ .wheel = 1 }, 0);
    EXPECT_FLOAT_EQ(camera.speed(), 20);
    prefs.invert_y_ = true;
    camera.configure(prefs);
    EXPECT_FLOAT_EQ(camera.speed(), 20);
    camera.update({ .look_delta = { 1, 3 } }, 0);
    editor::EditorCamera control;
    control.update({ .look_delta = { 2, -6 } }, 0);
    EXPECT_EQ(camera.data(1).view_, control.data(1).view_);
    camera.configure({});
    EXPECT_FLOAT_EQ(camera.speed(), 5);
}

TEST(EditorCamera, ExtremePitchRemainsUprightAndFinite) {
    editor::EditorCamera camera;
    camera.update({ .look_delta = { 0.0f, -100000.0f } }, 0.0f);
    const auto view = camera.data(1.0f).view_;
    for (int col = 0; col < 4; ++col)
        for (int row = 0; row < 4; ++row) EXPECT_TRUE(std::isfinite(view[col][row]));
    EXPECT_GT(view[1][1], 0.0f);
}

TEST(EditorCamera, ProjectionUsesViewportAspect) {
    editor::EditorCamera camera;
    const auto projection = camera.data(2.0f).projection_;
    EXPECT_NEAR(projection[1][1] / projection[0][0], 2.0f, 1e-4f);
    EXPECT_THROW(camera.data(0.0f), std::invalid_argument);
}

} // namespace
