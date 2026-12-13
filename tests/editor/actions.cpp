#include "asset/asset_manager.h"
#include "asset/res/mesh_asset.h"
#include "asset/gpu_resource_registry.h"
#include "common/nfd/file_dialog.h"
#include "vulcal_editor/core/editor_context.h"
#include "vulcal_editor/core/editor_registry.h"
#include "vulcal_editor/plugins/builtin_plugins.h"
#include "vulcal_editor/core/editor_session.h"
#include "scene/scene_serializer.h"
#include "engine/gl_context.h"
#include "render/renderer.h"
#include "scene/components.h"

#include <SDL3/SDL.h>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace {

vulchovy::render::MeshData triangle() {
    return { .vertices_ = {
                 { { -1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } },
                 { { 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } },
                 { { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } },
             },
             .indices_ = { 0, 1, 2 } };
}

class EditorActionsTest : public testing::Test {
protected:
    void SetUp() override {
        directory_ = std::filesystem::temp_directory_path() / ("vulcal_actions_" + base::UUID::generate().to_string());
        std::filesystem::create_directories(directory_ / "project");
        engine::GLContext::prepare_attributes();
        window_ = SDL_CreateWindow("Editor actions test", 64, 64, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
        ASSERT_NE(window_, nullptr) << SDL_GetError();
        graphics_      = std::make_unique<engine::GLContext>(window_);
        renderer_      = std::make_unique<vulchovy::render::Renderer>(graphics_->device());
        gpu_resources_ = std::make_unique<vulcal::asset::GPUResourceRegistry>(assets_, *renderer_);
        auto& files = registry_.interaction().files;
        files.open_file = [this](const auto& filter, const auto& directory) {
            last_filter_ = filter.extension;
            last_directory_ = directory;
            return open_path_;
        };
        files.save_file = [this](const auto&, const auto&, const auto&) { return save_path_; };
        registry_.add_plugin<editor::ScenePlugin>();
        registry_.add_plugin<editor::AssetPlugin>(assets_, *gpu_resources_);
        registry_.add_plugin<editor::ProjectPlugin>(assets_, *gpu_resources_);
        registry_.add_plugin<editor::BuildPlugin>(editor::BuildPlugin::Tools{
            .find_executable = [this](std::string_view name) {
                find_requests_.emplace_back(name);
                const auto it = executables_.find(std::string(name));
                return it == executables_.end() ? std::filesystem::path{} : it->second;
            },
            .run_process = [this](const auto& executable, const auto& arguments) {
                launched_executable_ = executable;
                launched_arguments_ = arguments;
                return process_exit_code_;
            },
        });
        ASSERT_EQ(registry_.execute("project.new", registry_.context(), editor::NewProjectParams{ directory_ / "project", "Test" }),
                  editor::OperatorResult::Finished);
    }

    void TearDown() override {
        registry_.clear();
        gpu_resources_.reset();
        renderer_.reset();
        graphics_.reset();
        if (window_) SDL_DestroyWindow(window_);
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        std::filesystem::remove_all(directory_);
    }

    editor::OperatorResult invoke(std::string_view id) { return registry_.invoke(id, registry_.context()); }

    void draw(vulchovy::render::MeshHandle mesh) {
        vulchovy::render::RenderData data;
        data.meshes_.push_back({ mesh, gpu_resources_->resolve(vulcal::asset::MaterialAssetID{}), glm::mat4{ 1.0f } });
        renderer_->begin_frame();
        try {
            renderer_->render(data, 64, 64);
        } catch (...) {
            renderer_->abort_frame();
            throw;
        }
        renderer_->end_frame();
    }

    void draw(vulchovy::render::MeshHandle mesh, vulchovy::render::MaterialHandle material) {
        vulchovy::render::RenderData data;
        data.meshes_.push_back({ mesh, material, glm::mat4{ 1.0f } });
        renderer_->begin_frame();
        try {
            renderer_->render(data, 64, 64);
        } catch (...) {
            renderer_->abort_frame();
            throw;
        }
        renderer_->end_frame();
    }

    void write_obj(float x) {
        std::ofstream output(*open_path_);
        output << "v " << x << " 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n";
    }

    void write_bmp(const std::filesystem::path& path, std::uint8_t red, std::uint8_t green, std::uint8_t blue) {
        constexpr std::int32_t width       = 2;
        constexpr std::int32_t height      = 2;
        constexpr std::uint32_t row_stride = 8;
        constexpr std::uint32_t image_size = row_stride * height;

        std::ofstream output(path, std::ios::binary);
        auto write_u16 = [&](std::uint16_t value) {
            const char bytes[2]{ static_cast<char>(value & 0xff), static_cast<char>((value >> 8) & 0xff) };
            output.write(bytes, 2);
        };
        auto write_u32 = [&](std::uint32_t value) {
            const char bytes[4]{ static_cast<char>(value & 0xff), static_cast<char>((value >> 8) & 0xff),
                                 static_cast<char>((value >> 16) & 0xff), static_cast<char>((value >> 24) & 0xff) };
            output.write(bytes, 4);
        };

        output.write("BM", 2);
        write_u32(14 + 40 + image_size);
        write_u16(0);
        write_u16(0);
        write_u32(54);
        write_u32(40);
        write_u32(static_cast<std::uint32_t>(width));
        write_u32(static_cast<std::uint32_t>(height));
        write_u16(1);
        write_u16(24);
        write_u32(0);
        write_u32(image_size);
        write_u32(2835);
        write_u32(2835);
        write_u32(0);
        write_u32(0);
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                output.put(static_cast<char>(blue));
                output.put(static_cast<char>(green));
                output.put(static_cast<char>(red));
            }
            output.put('\0');
            output.put('\0');
        }
    }

    std::filesystem::path directory_;
    SDL_Window* window_ = nullptr;
    std::unique_ptr<engine::GLContext> graphics_;
    std::unique_ptr<vulchovy::render::Renderer> renderer_;
    vulcal::asset::AssetManager assets_;
    std::unique_ptr<vulcal::asset::GPUResourceRegistry> gpu_resources_;
    editor::EditorSession context_;
    editor::EditorRegistry registry_{ context_ };
    std::optional<std::filesystem::path> open_path_;
    std::optional<std::filesystem::path> save_path_;
    std::string last_filter_;
    std::filesystem::path last_directory_;
    std::vector<std::string> find_requests_;
    std::unordered_map<std::string, std::filesystem::path> executables_;
    std::filesystem::path launched_executable_;
    std::vector<std::string> launched_arguments_;
    int process_exit_code_ = 0;
};

TEST_F(EditorActionsTest, BuildRequiresSavedBuildInfo) {
    EXPECT_THROW(registry_.execute("project.build", registry_.context()), std::logic_error);
    EXPECT_TRUE(find_requests_.empty());
    EXPECT_TRUE(launched_executable_.empty());
}

TEST_F(EditorActionsTest, BuildPassesAbsoluteProjectAndPlayerPaths) {
    const auto scene = context_.assets_directory() / "scenes" / "main.vscene";
    std::filesystem::create_directories(scene.parent_path());
    std::ofstream(scene) << "format_version: 1\nentities: []\n";
    context_.set_build_info(editor::BuildInfo{ .open_scene = "assets/scenes/main.vscene" });
    executables_["vulcal_build"] = directory_ / "tools" / "vulcal_build.exe";
    executables_["vulcal_player"] = directory_ / "tools" / "vulcal_player.exe";

    registry_.execute("project.build", registry_.context());

    EXPECT_EQ(find_requests_, (std::vector<std::string>{ "vulcal_build", "vulcal_player" }));
    EXPECT_EQ(launched_executable_, std::filesystem::absolute(executables_["vulcal_build"]));
    ASSERT_EQ(launched_arguments_.size(), 2u);
    EXPECT_EQ(std::filesystem::path{ launched_arguments_[0] }, std::filesystem::absolute(context_.project_file()));
    EXPECT_EQ(std::filesystem::path{ launched_arguments_[1] }, std::filesystem::absolute(executables_["vulcal_player"]));
}

TEST_F(EditorActionsTest, BuildReportsWhenBuildToolCannotBeFound) {
    const auto scene = context_.assets_directory() / "scenes" / "main.vscene";
    std::filesystem::create_directories(scene.parent_path());
    std::ofstream(scene) << "format_version: 1\nentities: []\n";
    context_.set_build_info(editor::BuildInfo{ .open_scene = "assets/scenes/main.vscene" });
    EXPECT_THROW(registry_.execute("project.build", registry_.context()), std::runtime_error);
    EXPECT_TRUE(launched_executable_.empty());
}

TEST_F(EditorActionsTest, BuildReportsNonzeroExitCode) {
    const auto scene = context_.assets_directory() / "scenes" / "main.vscene";
    std::filesystem::create_directories(scene.parent_path());
    std::ofstream(scene) << "format_version: 1\nentities: []\n";
    context_.set_build_info(editor::BuildInfo{ .open_scene = "assets/scenes/main.vscene" });
    executables_["vulcal_build"] = directory_ / "tools" / "vulcal_build.exe";
    executables_["vulcal_player"] = directory_ / "tools" / "vulcal_player.exe";
    process_exit_code_ = 7;

    EXPECT_THROW(registry_.execute("project.build", registry_.context()), std::runtime_error);
    EXPECT_EQ(launched_arguments_.size(), 2u);
}

TEST_F(EditorActionsTest, SavesOnlyExistingSceneWithinAssetsDirectory) {
    const auto scene = context_.assets_directory() / "scenes" / "main.vscene";
    std::filesystem::create_directories(scene.parent_path());
    std::ofstream(scene) << "format_version: 1\nentities: []\n";

    registry_.execute("project.build_settings", registry_.context(), editor::BuildSettingsParams{ scene, directory_ / "release" });
    ASSERT_TRUE(context_.project_info().build_info);
    EXPECT_EQ(context_.project_info().build_info->open_scene, "assets/scenes/main.vscene");
    EXPECT_EQ(context_.project_info().build_info->build_dir, std::filesystem::absolute(directory_ / "release"));
    EXPECT_THROW(registry_.execute("project.build_settings", registry_.context(),
                                   editor::BuildSettingsParams{ directory_ / "outside.vscene", {} }), std::invalid_argument);
}

TEST_F(EditorActionsTest, SavesUnnamedSceneThenReusesItsPath) {
    const auto entity = context_.document().create_entity();
    const auto scene  = context_.project_directory() / "level.vscene";
    save_path_        = scene;
    invoke("scene.save");
    ASSERT_TRUE(std::filesystem::exists(scene));
    EXPECT_FALSE(context_.document().scene_dirty());

    context_.document().set_component(entity, vulcal::scene::TagComponent{ .name_ = "Saved again" });
    ASSERT_TRUE(context_.document().scene_dirty());
    save_path_.reset();
    invoke("scene.save");
    EXPECT_FALSE(context_.document().scene_dirty());
    const auto loaded = vulcal::scene::SceneSerializer::deserialize(scene);
    bool found        = false;
    for (const auto e: loaded->registry().view<vulcal::scene::TagComponent>()) {
        found |= loaded->registry().get<vulcal::scene::TagComponent>(e).name_ == "Saved again";
    }
    EXPECT_TRUE(found);
}

TEST_F(EditorActionsTest, PlayingRejectsActionsBeforeOpeningDialogsOrChangingCaches) {
    const auto entity = context_.document().create_entity();
    entity.add_component<vulcal::scene::MeshRendererComponent>();
    entity.add_component<vulcal::scene::ScriptComponent>();
    const auto id = assets_.add_mesh(triangle());
    const auto cpu = assets_.load_mesh(id);
    const auto gpu = gpu_resources_->resolve(id);
    context_.begin_play();
    EXPECT_EQ(registry_.invoke("project.open", registry_.context()), editor::OperatorResult::Disabled);
    EXPECT_EQ(invoke("scene.open"), editor::OperatorResult::Disabled);
    EXPECT_EQ(invoke("scene.save_as"), editor::OperatorResult::Disabled);
    EXPECT_EQ(invoke("scene.save"), editor::OperatorResult::Disabled);
    EXPECT_EQ(invoke("scene.new"), editor::OperatorResult::Disabled);
    EXPECT_EQ(registry_.execute("project.new", registry_.context(), editor::NewProjectParams{ directory_ / "blocked", "Blocked" }),
              editor::OperatorResult::Disabled);
    EXPECT_EQ(invoke("script.assign"), editor::OperatorResult::Disabled);
    EXPECT_EQ(invoke("asset.import_mesh"), editor::OperatorResult::Disabled);
    EXPECT_EQ(invoke("asset.import_material"), editor::OperatorResult::Disabled);
    EXPECT_EQ(invoke("asset.import_texture"), editor::OperatorResult::Disabled);
    EXPECT_TRUE(last_filter_.empty());
    EXPECT_EQ(assets_.load_mesh(id), cpu);
    EXPECT_EQ(gpu_resources_->resolve(id), gpu);
    EXPECT_FALSE(std::filesystem::exists(directory_ / "blocked"));
    context_.end_play();
}

TEST_F(EditorActionsTest, CancelledSaveLeavesSceneUnnamedAndSelectionUnchanged) {
    const auto selected = context_.document().create_entity();
    EXPECT_EQ(invoke("scene.save"), editor::OperatorResult::Cancelled);
    EXPECT_TRUE(context_.document().scene_dirty());
    EXPECT_EQ(context_.document().save_scene(), editor::SceneDocument::SaveResult::NeedsPath);
    EXPECT_EQ(context_.selected_entity(), selected);
    EXPECT_FALSE(std::filesystem::exists(directory_ / "Untitled.vscene"));
}

TEST_F(EditorActionsTest, CancelledProjectOpenPreservesSceneAndCaches) {
    const auto selected = context_.document().create_entity();
    const auto id       = assets_.add_mesh(triangle());
    const auto cpu      = assets_.load_mesh(id);
    const auto gpu      = gpu_resources_->resolve(id);
    const auto revision = context_.document().scene_revision();
    EXPECT_EQ(registry_.invoke("project.open", registry_.context()), editor::OperatorResult::Cancelled);
    EXPECT_EQ(context_.document().scene_revision(), revision);
    EXPECT_EQ(context_.selected_entity(), selected);
    EXPECT_EQ(assets_.load_mesh(id), cpu);
    EXPECT_EQ(gpu_resources_->resolve(id), gpu);
}

TEST_F(EditorActionsTest, ProjectSwitchClearsCachesAndUsesNewRuntimeDirectory) {
    const auto old_id = assets_.add_mesh(triangle());
    const auto gpu    = gpu_resources_->resolve(old_id);
    context_.document().create_entity();
    editor::ProjectManager other;
    std::filesystem::create_directories(directory_ / "other");
    other.create_project(directory_ / "other", "Other");
    const vulcal::asset::MeshAssetID new_id{ 12 };
    vulcal::asset::MeshAsset::write(other.current_library_dir() / "12.vmesh", triangle());
    const auto revision = context_.document().scene_revision();

    registry_.execute("project.open", registry_.context(), editor::FileParams{ other.current_project_file() });
    EXPECT_FALSE(context_.selected_entity());
    EXPECT_EQ(context_.library_directory(), other.current_library_dir());
    EXPECT_EQ(context_.document().scene_revision(), revision + 1);
    EXPECT_FALSE(assets_.load_mesh(old_id));
    ASSERT_TRUE(assets_.load_mesh(new_id));
    EXPECT_THROW(draw(gpu), std::invalid_argument);
    EXPECT_NO_THROW(draw(gpu_resources_->resolve(new_id)));
}

TEST_F(EditorActionsTest, FailedProjectOpenPreservesSceneAndCaches) {
    const auto selected = context_.document().create_entity();
    const auto id       = assets_.add_mesh(triangle());
    const auto cpu      = assets_.load_mesh(id);
    const auto gpu      = gpu_resources_->resolve(id);
    open_path_          = directory_ / "missing.vproj";
    EXPECT_THROW(registry_.invoke("project.open", registry_.context()), std::exception);
    EXPECT_EQ(context_.selected_entity(), selected);
    EXPECT_EQ(assets_.load_mesh(id), cpu);
    EXPECT_EQ(gpu_resources_->resolve(id), gpu);
}

TEST_F(EditorActionsTest, SceneOpenClearsSelectionWithoutResettingAssets) {
    save_path_ = context_.project_directory() / "level.vscene";
    invoke("scene.save_as");
    context_.document().create_entity();
    const auto id  = assets_.add_mesh(triangle());
    const auto gpu = gpu_resources_->resolve(id);
    open_path_     = save_path_;
    invoke("scene.open");
    EXPECT_FALSE(context_.selected_entity());
    EXPECT_EQ(context_.scene().registry().view<vulcal::scene::TagComponent>().size(), 3u);
    EXPECT_EQ(gpu_resources_->resolve(id), gpu);
}

TEST_F(EditorActionsTest, UndoImportRestoresOnlyTheReferenceAndKeepsCookedData) {
    using namespace vulcal::scene;
    auto& doc = context_.document();
    const auto entity = doc.create_entity();
    doc.add_component<MeshRendererComponent>(entity);
    open_path_ = context_.assets_directory() / "triangle.obj";
    write_obj(-1.0f);
    ASSERT_EQ(invoke("asset.import_mesh"), editor::OperatorResult::Finished);
    const auto id = entity.get_component<MeshRendererComponent>().mesh_asset_id_;
    ASSERT_FALSE(id.is_nil());
    ASSERT_TRUE(doc.undo());
    EXPECT_TRUE(entity.get_component<MeshRendererComponent>().mesh_asset_id_.is_nil());
    assets_.clear();
    EXPECT_TRUE(assets_.load_mesh(id));
    ASSERT_TRUE(doc.redo());
    EXPECT_EQ(entity.get_component<MeshRendererComponent>().mesh_asset_id_, id);
}

TEST_F(EditorActionsTest, ReimportRefreshesSelectedEntityCpuAndGpuData) {
    const auto target = context_.document().create_entity();
    target.add_component<vulcal::scene::MeshRendererComponent>();
    open_path_ = context_.assets_directory() / "triangle.obj";
    write_obj(-1.0f);
    invoke("asset.import_mesh");
    const auto id = target.get_component<vulcal::scene::MeshRendererComponent>().mesh_asset_id_;
    EXPECT_EQ(last_filter_, "obj");
    EXPECT_EQ(last_directory_, context_.assets_directory());
    EXPECT_EQ(context_.selected_entity(), target);
    const auto cpu = assets_.load_mesh(id);
    ASSERT_TRUE(cpu);
    const auto gpu      = gpu_resources_->resolve(id);
    const auto material = gpu_resources_->resolve(vulcal::asset::MaterialAssetID{});

    write_obj(-2.0f);
    invoke("asset.import_mesh");
    EXPECT_EQ(target.get_component<vulcal::scene::MeshRendererComponent>().mesh_asset_id_, id);
    const auto reloaded = assets_.load_mesh(id);
    ASSERT_TRUE(reloaded);
    EXPECT_NE(reloaded, cpu);
    EXPECT_FLOAT_EQ(reloaded->vertices_[0].position.x, -2.0f);
    EXPECT_THROW(draw(gpu), std::invalid_argument);
    EXPECT_NE(gpu_resources_->resolve(id), gpu);
    EXPECT_EQ(gpu_resources_->resolve(vulcal::asset::MaterialAssetID{}), material);
}

TEST_F(EditorActionsTest, ImportTextureRefreshesSelectedEntityTextureCache) {
    const auto target = context_.document().create_entity();
    target.add_component<vulcal::scene::SpriteRendererComponent>();
    open_path_ = context_.assets_directory() / "sprite.bmp";
    write_bmp(*open_path_, 10, 20, 30);

    invoke("asset.import_texture");
    const auto id = target.get_component<vulcal::scene::SpriteRendererComponent>().texture_asset_id_;
    EXPECT_EQ(last_filter_, "png,jpg,jpeg,bmp,tga");
    EXPECT_EQ(last_directory_, context_.assets_directory());
    EXPECT_EQ(context_.selected_entity(), target);
    const auto cpu = assets_.load_texture(id);
    ASSERT_TRUE(cpu);
    ASSERT_EQ(cpu->pixels_.size(), 16u);
    EXPECT_EQ(cpu->pixels_[0], 10u);
    EXPECT_EQ(cpu->pixels_[1], 20u);
    EXPECT_EQ(cpu->pixels_[2], 30u);
    const auto gpu = gpu_resources_->resolve(id);
    ASSERT_NE(gpu.value_, 0u);

    write_bmp(*open_path_, 40, 50, 60);
    invoke("asset.import_texture");
    EXPECT_EQ(target.get_component<vulcal::scene::SpriteRendererComponent>().texture_asset_id_, id);
    const auto reloaded = assets_.load_texture(id);
    ASSERT_TRUE(reloaded);
    EXPECT_NE(reloaded, cpu);
    EXPECT_EQ(reloaded->pixels_[0], 40u);
    EXPECT_NE(gpu_resources_->resolve(id), gpu);
}

TEST_F(EditorActionsTest, ImportTextureRequiresSelectedSpriteRenderer) {
    auto target = context_.document().create_entity();
    target.add_component<vulcal::scene::SpriteRendererComponent>();
    context_.document().create_entity();

    EXPECT_EQ(invoke("asset.import_texture"), editor::OperatorResult::Disabled);
    context_.select(target);
    EXPECT_EQ(invoke("asset.import_texture"), editor::OperatorResult::Cancelled);
    EXPECT_TRUE(target.get_component<vulcal::scene::SpriteRendererComponent>().texture_asset_id_.is_nil());
}

TEST_F(EditorActionsTest, ImportMaterialRefreshesSelectedEntityMaterialCache) {
    const auto target = context_.document().create_entity();
    target.add_component<vulcal::scene::MeshRendererComponent>();
    open_path_ = context_.assets_directory() / "surface.vmat";
    {
        std::ofstream output(*open_path_);
        output << "format_version: 1\nalbedo: [0.2, 0.3, 0.4]\nmetallic: 0.1\nroughness: 0.4\n";
    }

    invoke("asset.import_material");
    const auto id = target.get_component<vulcal::scene::MeshRendererComponent>().material_asset_id_;
    EXPECT_EQ(last_filter_, "vmat");
    EXPECT_EQ(last_directory_, context_.assets_directory());
    EXPECT_EQ(context_.selected_entity(), target);
    const auto cpu = assets_.load_material(id);
    ASSERT_TRUE(cpu);
    EXPECT_FLOAT_EQ(cpu->roughness_, 0.4f);
    const auto mesh = gpu_resources_->resolve(assets_.add_mesh(triangle()));
    const auto gpu  = gpu_resources_->resolve(id);
    EXPECT_NO_THROW(draw(mesh, gpu));

    {
        std::ofstream output(*open_path_);
        output << "format_version: 1\nalbedo: [0.8, 0.7, 0.6]\nmetallic: 0.9\nroughness: 0.2\n";
    }
    invoke("asset.import_material");
    EXPECT_EQ(target.get_component<vulcal::scene::MeshRendererComponent>().material_asset_id_, id);
    const auto reloaded = assets_.load_material(id);
    ASSERT_TRUE(reloaded);
    EXPECT_NE(reloaded, cpu);
    EXPECT_FLOAT_EQ(reloaded->roughness_, 0.2f);
    EXPECT_THROW(draw(mesh, gpu), std::invalid_argument);
    const auto replacement = gpu_resources_->resolve(id);
    EXPECT_NE(replacement, gpu);
    EXPECT_NO_THROW(draw(mesh, replacement));
}

TEST_F(EditorActionsTest, PickerOperatorsRevalidateSelectionAndReportCancellation) {
    using namespace editor;
    auto& registry = registry_;
    const auto target = context_.document().create_entity();
    const EditorContext request(context_, target);
    EXPECT_FALSE(registry.poll("script.assign", request));
    target.add_component<vulcal::scene::ScriptComponent>();
    EXPECT_EQ(registry.invoke("script.assign", request), OperatorResult::Cancelled);
    EXPECT_EQ(last_filter_, "lua");
    const auto other = context_.document().create_entity();
    other.add_component<vulcal::scene::ScriptComponent>();
    open_path_ = context_.assets_directory() / "selected.lua";
    std::ofstream(*open_path_) << "return {}";
    EXPECT_EQ(registry.invoke("script.assign", request), OperatorResult::Disabled);
    EXPECT_TRUE(other.get_component<vulcal::scene::ScriptComponent>().script_path_.empty());
    context_.select(target);
    EXPECT_EQ(registry.invoke("script.assign", request), OperatorResult::Finished);
    EXPECT_EQ(target.get_component<vulcal::scene::ScriptComponent>().script_path_, "assets/selected.lua");
}

TEST_F(EditorActionsTest, FilePickerChangesCannotRedirectAnInvocationOrStartHistory) {
    using namespace editor;
    using namespace vulcal::scene;
    auto& doc = context_.document();
    const auto target = doc.create_entity();
    target.add_component<ScriptComponent>();
    const auto other = doc.create_entity();
    other.add_component<ScriptComponent>();
    context_.select(target);
    const auto file = context_.assets_directory() / "script.lua";
    std::ofstream(file) << "return {}";
    registry_.interaction().files.open_file = [&](const auto&, const auto&) {
        context_.select(other);
        return file;
    };
    EXPECT_EQ(invoke("script.assign"), OperatorResult::Disabled);
    EXPECT_TRUE(other.get_component<ScriptComponent>().script_path_.empty());
    EXPECT_TRUE(target.get_component<ScriptComponent>().script_path_.empty());
    EXPECT_EQ(doc.undo_label(), "Create Entity");
    context_.select(target);
    EXPECT_EQ(registry_.execute("script.assign", registry_.context(), FileParams{ file }), OperatorResult::Finished);
    EXPECT_EQ(target.get_component<ScriptComponent>().script_path_, "assets/script.lua");
    registry_.interaction().files.save_file = [&](const auto&, const auto&, const auto&) {
        doc.new_scene();
        return context_.assets_directory() / "wrong.vscene";
    };
    EXPECT_EQ(invoke("scene.save_as"), OperatorResult::Disabled);
    EXPECT_FALSE(doc.has_scene_file());
    EXPECT_FALSE(std::filesystem::exists(context_.assets_directory() / "wrong.vscene"));
}

TEST_F(EditorActionsTest, AssignsProjectRelativeScriptPathFromProject) {
    const auto target = context_.document().create_entity();
    target.add_component<vulcal::scene::ScriptComponent>();
    open_path_ = context_.project_directory() / "scripts" / "player.lua";
    std::filesystem::create_directories(open_path_->parent_path());
    std::ofstream(*open_path_) << "return {}\n";

    invoke("script.assign");

    EXPECT_EQ(last_filter_, "lua");
    EXPECT_EQ(last_directory_, context_.assets_directory());
    EXPECT_EQ(target.get_component<vulcal::scene::ScriptComponent>().script_path_, "scripts/player.lua");
    ASSERT_TRUE(context_.document().undo());
    EXPECT_TRUE(target.get_component<vulcal::scene::ScriptComponent>().script_path_.empty());
    ASSERT_TRUE(context_.document().redo());
    EXPECT_EQ(target.get_component<vulcal::scene::ScriptComponent>().script_path_, "scripts/player.lua");
}

TEST_F(EditorActionsTest, RejectsScriptSelectionOutsideProject) {
    const auto target                                                    = context_.document().create_entity();
    target.add_component<vulcal::scene::ScriptComponent>().script_path_ = "Assets/Scripts/old.lua";
    open_path_                                                           = directory_ / "outside.lua";
    std::ofstream(*open_path_) << "return {}\n";

    EXPECT_THROW(invoke("script.assign"), std::invalid_argument);
    EXPECT_EQ(target.get_component<vulcal::scene::ScriptComponent>().script_path_, "Assets/Scripts/old.lua");
}

TEST_F(EditorActionsTest, RejectsScriptSymlinkThatResolvesOutsideProject) {
    const auto target = context_.document().create_entity();
    target.add_component<vulcal::scene::ScriptComponent>();
    const auto outside = directory_ / "outside.lua";
    std::ofstream(outside) << "return {}\n";
    const auto alias = context_.assets_directory() / "escape.lua";
    std::error_code error;
    std::filesystem::create_symlink(outside, alias, error);
    if (error) GTEST_SKIP() << "symlink creation unavailable: " << error.message();
    open_path_ = alias;

    EXPECT_THROW(invoke("script.assign"), std::invalid_argument);
    EXPECT_TRUE(target.get_component<vulcal::scene::ScriptComponent>().script_path_.empty());
}

TEST_F(EditorActionsTest, ImportRequiresSelectedMeshRenderer) {
    const auto target = context_.document().create_entity();
    target.add_component<vulcal::scene::MeshRendererComponent>();
    context_.document().create_entity();

    EXPECT_EQ(invoke("asset.import_mesh"), editor::OperatorResult::Disabled);
    EXPECT_EQ(invoke("asset.import_material"), editor::OperatorResult::Disabled);
    EXPECT_EQ(invoke("asset.import_texture"), editor::OperatorResult::Disabled);
    EXPECT_TRUE(target.get_component<vulcal::scene::MeshRendererComponent>().mesh_asset_id_.is_nil());

    context_.select(vulcal::scene::Entity{});
    EXPECT_EQ(invoke("asset.import_mesh"), editor::OperatorResult::Disabled);
    EXPECT_EQ(invoke("asset.import_material"), editor::OperatorResult::Disabled);
    EXPECT_EQ(invoke("asset.import_texture"), editor::OperatorResult::Disabled);
}

TEST_F(EditorActionsTest, CancelledImportPreservesSelectedMeshAndCaches) {
    const auto target = context_.document().create_entity();
    target.add_component<vulcal::scene::MeshRendererComponent>();
    const auto id                                                               = assets_.add_mesh(triangle());
    target.get_component<vulcal::scene::MeshRendererComponent>().mesh_asset_id_ = id;
    const auto cpu                                                              = assets_.load_mesh(id);
    const auto gpu                                                              = gpu_resources_->resolve(id);

    EXPECT_EQ(invoke("asset.import_mesh"), editor::OperatorResult::Cancelled);
    EXPECT_EQ(context_.selected_entity(), target);
    EXPECT_EQ(target.get_component<vulcal::scene::MeshRendererComponent>().mesh_asset_id_, id);
    EXPECT_EQ(assets_.load_mesh(id), cpu);
    EXPECT_EQ(gpu_resources_->resolve(id), gpu);
}

TEST_F(EditorActionsTest, FailedImportPreservesSelectedMeshAndCaches) {
    const auto target = context_.document().create_entity();
    target.add_component<vulcal::scene::MeshRendererComponent>();
    const auto id                                                               = assets_.add_mesh(triangle());
    target.get_component<vulcal::scene::MeshRendererComponent>().mesh_asset_id_ = id;
    const auto cpu                                                              = assets_.load_mesh(id);
    const auto gpu                                                              = gpu_resources_->resolve(id);
    open_path_                                                                  = context_.assets_directory() / "missing.obj";

    EXPECT_THROW(invoke("asset.import_mesh"), std::invalid_argument);
    EXPECT_EQ(context_.selected_entity(), target);
    EXPECT_EQ(target.get_component<vulcal::scene::MeshRendererComponent>().mesh_asset_id_, id);
    EXPECT_EQ(assets_.load_mesh(id), cpu);
    EXPECT_EQ(gpu_resources_->resolve(id), gpu);
}

TEST_F(EditorActionsTest, GuardedOperationRecordsTheLatestError) {
    registry_.interaction().run_guarded([] { throw std::runtime_error("first"); });
    registry_.interaction().run_guarded([] { throw std::runtime_error("second"); });
    const auto error = registry_.interaction().take_error();
    ASSERT_TRUE(error);
    EXPECT_EQ(*error, "second");
    EXPECT_FALSE(registry_.interaction().take_error());
}

} // namespace
