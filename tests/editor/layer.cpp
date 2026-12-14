#include "vulcal_editor/editor_layer.h"
#include "vulcal_editor/editor_camera.h"
#include "vulcal_editor/project/project_session.h"
#include "vulcal_editor/ui/ui_layout.h"
#include "vulcal_editor/core/editor_context.h"
#include "vulcal_editor/plugins/builtin_plugins.h"
#include "vulcal_editor/plugins/command_search.h"
#include "vulcal_editor/plugins/console_plugin.h"
#include "vulcal_editor/plugins/preferences_plugin.h"
#include "vulcal_editor/plugins/workspace_plugin.h"
#include "engine/application.h"
#include "render/frame_graph/builder.h"
#include "scene/components.h"

#include <IconsLucide.h>
#include <SDL3/SDL.h>
#include <gtest/gtest.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <memory>
#include <fstream>
#include <sstream>
#include <spdlog/sinks/ostream_sink.h>
#include <spdlog/spdlog.h>

namespace {

class RuntimeSceneObserver {
public:
    RuntimeSceneObserver() {
        sink_ = std::make_shared<spdlog::sinks::ostream_sink_mt>(output_);
        spdlog::default_logger()->sinks().push_back(sink_);
    }
    ~RuntimeSceneObserver() { std::erase(spdlog::default_logger()->sinks(), sink_); }
    std::string output() const { return output_.str(); }
private:
    std::ostringstream output_;
    std::shared_ptr<spdlog::sinks::ostream_sink_mt> sink_;
};

class ScriptProject {
public:
    ScriptProject() {
        directory = std::filesystem::temp_directory_path() / ("vulcal_play_" + base::UUID::generate().to_string());
        std::filesystem::create_directories(directory);
    }
    ~ScriptProject() { std::filesystem::remove_all(directory); }
    vulcal::scene::Entity prepare(editor::EditorSession& context) {
        context.document().set_scene(std::make_unique<vulcal::scene::Scene>());
        const auto entity = context.document().create_entity();
        entity.add_component<vulcal::scene::ScriptComponent>().script_path_ = "assets/lifecycle.lua";
        std::ofstream script(directory / "assets/lifecycle.lua");
        script << "function on_create() entity:set_translation(10, 0, 0) end\n"
                  "function on_update(dt) local x,y,z = entity:get_translation(); entity:set_translation(x + dt, y, z) end\n"
                  "function on_destroy() entity:set_translation(999, 0, 0); Log.info('Destroyed ' .. entity.name .. ' at ' .. entity:get_translation()) end\n";
        return entity;
    }
    std::filesystem::path directory;
};

class EditorLayerTest : public testing::Test {
protected:
    void SetUp() override { start_layer({}); }

    void start_layer(const std::filesystem::path& settings) {
        application_ = std::make_unique<engine::Application>(engine::ApplicationCreateInfo{
            .width  = 1000,
            .height = 700,
            .title  = "Editor input test",
        });
        auto layer   = std::make_unique<editor::EditorLayer>(settings);
        layer_       = layer.get();
        application_->push_layer(std::move(layer));
        // Feed ImGui input directly so OS mouse motion cannot overwrite test events.
        application_->get_window().set_event_callback({});
        SDL_HideWindow(application_->get_window().handle());
        ImGui::GetIO().IniFilename                  = nullptr;
        ImGui::GetIO().ConfigInputTrickleEventQueue = false;
        frame();
        frame();
        frame();
    }

    void create_project(const std::filesystem::path& path, std::string name) {
        auto& registry = layer_->registry();
        ASSERT_EQ(registry.execute("project.new", registry.context(), editor::NewProjectParams{ path, std::move(name) }),
                  editor::OperatorResult::Finished);
    }

    void frame() {
        application_->get_window().poll_events();
        layer_->on_update(base::Timestep{ 1.0f / 60.0f });
        layer_->on_render();
    }

    void click(ImVec2 position, int button = ImGuiMouseButton_Left) {
        auto& io = ImGui::GetIO();
        io.AddMousePosEvent(position.x, position.y);
        frame();
        io.AddMouseButtonEvent(button, true);
        frame();
        io.AddMouseButtonEvent(button, false);
        frame();
    }

    void add_entity() {
        const auto* hierarchy = ImGui::FindWindowByName("###window.hierarchy");
        ASSERT_NE(hierarchy, nullptr);
        click({ hierarchy->Pos.x + 40.0f, hierarchy->Pos.y + 300.0f }, ImGuiMouseButton_Right);
        frame();
        ASSERT_EQ(ImGui::GetCurrentContext()->OpenPopupStack.Size, 1);
        auto* popup = ImGui::GetCurrentContext()->OpenPopupStack[0].Window;
        ASSERT_NE(popup, nullptr);
        click({ popup->DC.CursorStartPos.x + 30.0f, popup->DC.CursorStartPos.y + ImGui::GetFontSize() * 0.5f });
        frame();
        frame();
    }

    void press_key(ImGuiKey key) {
        ImGui::GetIO().AddKeyEvent(key, true);
        frame();
        ImGui::GetIO().AddKeyEvent(key, false);
        frame();
        frame();
        frame();
    }

    void press_ctrl_shortcut(ImGuiKey key, bool shift = false) {
        auto& io = ImGui::GetIO();
        io.AddKeyEvent(ImGuiMod_Ctrl, true);
        if (shift) io.AddKeyEvent(ImGuiMod_Shift, true);
        io.AddKeyEvent(key, true);
        frame();
        io.AddKeyEvent(key, false);
        if (shift) io.AddKeyEvent(ImGuiMod_Shift, false);
        io.AddKeyEvent(ImGuiMod_Ctrl, false);
        frame();
        frame();
    }

    float hierarchy_height() const { return ImGui::FindWindowByName("###window.hierarchy")->ContentSize.y; }

    std::unique_ptr<engine::Application> application_;
    editor::EditorLayer* layer_ = nullptr;
};

TEST_F(EditorLayerTest, F3InvokesNewProjectAndDoesNotReplaceItsDraft) {
    using namespace editor;
    auto& registry = layer_->registry();
    press_key(ImGuiKey_F3);
    ASSERT_EQ(registry.pending_operator(), CommandSearchPlugin::command);
    ASSERT_TRUE(ImGui::GetIO().WantTextInput);
    ImGui::GetIO().AddInputCharactersUTF8("project.new");
    frame();
    press_key(ImGuiKey_Enter);
    ASSERT_EQ(registry.pending_operator(), "project.new");
    ASSERT_EQ(ImGui::GetCurrentContext()->OpenPopupStack.Size, 1);
    EXPECT_EQ(ImGui::GetCurrentContext()->OpenPopupStack[0].Window, ImGui::FindWindowByName("New Project"));
    press_key(ImGuiKey_F3);
    EXPECT_EQ(registry.pending_operator(), "project.new");
    EXPECT_FALSE(layer_->session().has_project());
    registry.cancel_operator();
    frame();
    EXPECT_TRUE(ImGui::GetCurrentContext()->OpenPopupStack.empty());
}

TEST_F(EditorLayerTest, EditMenuSearchAndF3ShareHistoryAndRespectTextEditing) {
    using namespace editor;
    auto& registry = layer_->registry();
    auto& session = layer_->session();
    auto& io = ImGui::GetIO();
    click({ 55.0f, ImGui::GetFontSize() * 0.5f });
    ASSERT_EQ(ImGui::GetCurrentContext()->OpenPopupStack.Size, 1);
    auto* menu = ImGui::GetCurrentContext()->OpenPopupStack[0].Window;
    ASSERT_NE(menu, nullptr);
    ImGui::ActivateItemByID(menu->GetID("###editor.command_search"));
    frame();
    frame();
    frame();
    ASSERT_EQ(registry.pending_operator(), CommandSearchPlugin::command);
    io.AddInputCharactersUTF8("create ENTITY");
    frame();
    press_key(ImGuiKey_Enter);
    EXPECT_TRUE(registry.pending_operator().empty());
    ASSERT_TRUE(session.selected_entity());
    EXPECT_EQ(session.document().undo_label(), "Create Entity");
    const auto* inspector = ImGui::FindWindowByName("###window.inspector");
    ASSERT_NE(inspector, nullptr);
    click({ inspector->DC.CursorStartPos.x + 42, inspector->DC.CursorStartPos.y + ImGui::GetFrameHeight() * 0.5f });
    ASSERT_TRUE(io.WantTextInput);
    press_key(ImGuiKey_F3);
    EXPECT_TRUE(registry.pending_operator().empty());
    press_key(ImGuiKey_Escape);
    press_key(ImGuiKey_F3);
    ASSERT_EQ(registry.pending_operator(), CommandSearchPlugin::command);
    io.AddInputCharactersUTF8("undo create");
    frame();
    press_key(ImGuiKey_Enter);
    EXPECT_TRUE(registry.pending_operator().empty());
    EXPECT_TRUE(session.document().can_redo());
    EXPECT_FALSE(session.document().can_undo());
}

TEST_F(EditorLayerTest, CommandSearchInvokesNativePickerAndCanBeUninstalled) {
    using namespace editor;
    auto& registry = layer_->registry();
    int pickers = 0;
    registry.interaction().files.open_file = [&](const auto&, const auto&) -> std::optional<std::filesystem::path> {
        ++pickers;
        EXPECT_TRUE(ImGui::GetCurrentContext()->BeginPopupStack.empty());
        EXPECT_TRUE(registry.pending_operator().empty());
        return {};
    };
    press_key(ImGuiKey_F3);
    ImGui::GetIO().AddInputCharactersUTF8("open project");
    frame();
    press_key(ImGuiKey_Enter);
    EXPECT_EQ(pickers, 1);
    EXPECT_TRUE(registry.pending_operator().empty());
    EXPECT_FALSE(layer_->session().has_project());
    ASSERT_TRUE(registry.remove_plugin(CommandSearchPlugin::id));
    press_key(ImGuiKey_F3);
    EXPECT_TRUE(registry.pending_operator().empty());
    EXPECT_TRUE(ImGui::GetCurrentContext()->OpenPopupStack.empty());
}

TEST_F(EditorLayerTest, NewSceneShortcutReplacesScene) {
    ScriptProject project;
    create_project(project.directory, "Shortcuts");
    frame();
    const auto initial_height = hierarchy_height();
    add_entity();
    ASSERT_GT(hierarchy_height(), initial_height);
    press_ctrl_shortcut(ImGuiKey_N);
    EXPECT_FLOAT_EQ(hierarchy_height(), initial_height);
}

TEST_F(EditorLayerTest, DuplicateShortcutSelectsACopyThatSurvivesSaveAndReopen) {
    using namespace vulcal::scene;
    ScriptProject project;
    create_project(project.directory, "Shortcuts");
    auto& context = layer_->session();
    const auto file = context.assets_directory() / "level.vscene";
    const auto source = context.document().create_entity();
    context.document().set_component(source, TagComponent{ .name_ = "Cube" });
    const auto original_transform = TransformComponent{ .translation_ = { 1.0f, 2.0f, 3.0f } };
    context.document().set_component(source, original_transform);
    context.document().save_scene_as(file);
    const auto entity_count = context.scene().registry().view<TagComponent>().size();
    const auto source_id = source.get_component<IDComponent>().id_;
    context.select({});
    frame();
    press_ctrl_shortcut(ImGuiKey_D);
    EXPECT_FALSE(context.document().scene_dirty());
    EXPECT_EQ(context.scene().registry().view<TagComponent>().size(), entity_count);

    context.select(source);
    frame();
    press_ctrl_shortcut(ImGuiKey_D);
    const auto copy = context.selected_entity();
    ASSERT_TRUE(copy);
    ASSERT_NE(copy, source);
    const auto copy_id = copy.get_component<IDComponent>().id_;
    EXPECT_NE(copy_id, source_id);
    EXPECT_EQ(copy.get_component<TagComponent>().name_, "Cube Copy");
    EXPECT_EQ(copy.get_component<TransformComponent>(), original_transform);
    EXPECT_EQ(context.scene().registry().view<TagComponent>().size(), entity_count + 1);
    EXPECT_TRUE(context.document().scene_dirty());

    auto moved = original_transform;
    moved.translation_.x = 9.0f;
    context.document().set_component(copy, moved);
    EXPECT_EQ(source.get_component<TransformComponent>(), original_transform);
    ASSERT_EQ(context.document().save_scene(), editor::SceneDocument::SaveResult::Saved);
    context.document().open_scene(file);
    const auto saved_source = context.scene().find_by_id(source_id);
    const auto saved_copy = context.scene().find_by_id(copy_id);
    ASSERT_TRUE(saved_source);
    ASSERT_TRUE(saved_copy);
    EXPECT_EQ(saved_source.get_component<TransformComponent>(), original_transform);
    EXPECT_EQ(saved_copy.get_component<TransformComponent>(), moved);
}

TEST_F(EditorLayerTest, DuplicateShortcutDoesNotRunDuringTextEditingOrPlay) {
    ScriptProject project;
    create_project(project.directory, "Shortcuts");
    auto& context = layer_->session();
    const auto source = context.document().create_entity();
    const auto revision = context.document().scene_revision();
    frame();
    const auto* inspector = ImGui::FindWindowByName("###window.inspector");
    ASSERT_NE(inspector, nullptr);
    click({ inspector->DC.CursorStartPos.x + 30.0f, inspector->DC.CursorStartPos.y + ImGui::GetFrameHeight() * 0.5f });
    ASSERT_TRUE(ImGui::GetIO().WantTextInput);
    press_ctrl_shortcut(ImGuiKey_D);
    EXPECT_TRUE(ImGui::GetIO().WantTextInput);
    EXPECT_EQ(context.selected_entity(), source);
    EXPECT_EQ(context.document().scene_revision(), revision);

    auto& io = ImGui::GetIO();
    io.AddKeyEvent(ImGuiKey_Escape, true);
    frame();
    io.AddKeyEvent(ImGuiKey_Escape, false);
    frame();
    ASSERT_FALSE(io.WantTextInput);

    layer_->play();
    ASSERT_TRUE(context.playing());
    const auto runtime_selection = context.selected_entity();
    ASSERT_TRUE(runtime_selection);
    frame();
    press_ctrl_shortcut(ImGuiKey_D);
    EXPECT_EQ(context.selected_entity(), runtime_selection);
    EXPECT_EQ(context.document().scene_revision(), revision);
    layer_->stop();
}

TEST_F(EditorLayerTest, WindowTitleShowsSceneNameAndUnsavedMarker) {
    ScriptProject project;
    create_project(project.directory, "Title");
    auto& context = layer_->session();
    auto& window = application_->get_window();
    frame();
    EXPECT_STREQ(SDL_GetWindowTitle(window.handle()), "Editor input test - Untitled.vscene");

    const auto entity = context.document().create_entity();
    frame();
    EXPECT_STREQ(SDL_GetWindowTitle(window.handle()), "Editor input test - Untitled.vscene *");

    context.document().save_scene_as(context.assets_directory() / "level.vscene");
    frame();
    EXPECT_STREQ(SDL_GetWindowTitle(window.handle()), "Editor input test - level.vscene");

    context.document().set_component(entity, vulcal::scene::TagComponent{ .name_ = "Renamed" });
    frame();
    EXPECT_STREQ(SDL_GetWindowTitle(window.handle()), "Editor input test - level.vscene *");
    EXPECT_EQ(window.title(), "Editor input test - level.vscene *");
}

TEST_F(EditorLayerTest, FailedRestoreLeavesTheEditorUsableForRecoveryWithoutRepeatedErrors) {
    ScriptProject project;
    create_project(project.directory, "Recovery");
    auto& session = layer_->session();
    auto& doc = session.document();
    const editor::EditorContext ctx(session);
    struct Unknown { int value_; };
    // Simulate a plugin bypassing the document. Undo refuses to silently drop unknown data.
    EXPECT_THROW(doc.transaction("Bad plugin", [&] {
        doc.create_entity().add_component<Unknown>();
        return editor::EditDecision::Cancel;
    }), std::logic_error);
    ASSERT_TRUE(doc.history_faulted());
    frame();
    frame();
    EXPECT_TRUE(application_->get_window().title().ends_with(" *"));
    EXPECT_FALSE(ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupLevel | ImGuiPopupFlags_AnyPopupId));
    for (const auto* id: { "entity.create", "entity.delete", "scene.save", "scene.play", "edit.undo", "edit.redo" }) {
        EXPECT_FALSE(layer_->registry().poll(id, ctx)) << id;
    }
    EXPECT_TRUE(layer_->registry().poll("scene.open", ctx));
    press_ctrl_shortcut(ImGuiKey_N);
    EXPECT_FALSE(doc.history_faulted());
    EXPECT_FALSE(doc.scene_dirty());
    EXPECT_TRUE(layer_->registry().poll("entity.create", ctx));
}

TEST_F(EditorLayerTest, NewSceneShortcutDoesNotRunWithoutProject) {
    ASSERT_FALSE(layer_->session().has_project());
    ASSERT_TRUE(layer_->session().has_scene());
    add_entity();
    const auto selected = layer_->session().selected_entity();
    ASSERT_TRUE(selected);
    const auto height = hierarchy_height();
    press_ctrl_shortcut(ImGuiKey_N);
    EXPECT_FLOAT_EQ(hierarchy_height(), height);
    EXPECT_EQ(layer_->session().selected_entity(), selected);
}

TEST_F(EditorLayerTest, NewSceneShortcutDoesNotInterruptTextEditing) {
    ScriptProject project;
    create_project(project.directory, "Shortcuts");
    frame();
    add_entity();
    const auto height     = hierarchy_height();
    const auto* inspector = ImGui::FindWindowByName("###window.inspector");
    ASSERT_NE(inspector, nullptr);
    click({ inspector->DC.CursorStartPos.x + 30.0f, inspector->DC.CursorStartPos.y + ImGui::GetFrameHeight() * 0.5f });
    ASSERT_TRUE(ImGui::GetIO().WantTextInput);
    press_ctrl_shortcut(ImGuiKey_N);
    EXPECT_FLOAT_EQ(hierarchy_height(), height);
    EXPECT_TRUE(ImGui::GetIO().WantTextInput);
}

TEST_F(EditorLayerTest, NewSceneShortcutDoesNotRunWhileProjectDialogIsOpen) {
    ScriptProject project;
    create_project(project.directory, "Shortcuts");
    frame();
    add_entity();
    const auto height = hierarchy_height();
    click({ 15.0f, ImGui::GetFontSize() * 0.5f });
    frame();
    ASSERT_EQ(ImGui::GetCurrentContext()->OpenPopupStack.Size, 1);
    const auto* menu = ImGui::GetCurrentContext()->OpenPopupStack[0].Window;
    ASSERT_NE(menu, nullptr);
    click({ menu->DC.CursorStartPos.x + 30.0f, menu->DC.CursorStartPos.y + ImGui::GetFontSize() * 0.5f });
    frame();
    const auto* dialog = ImGui::FindWindowByName("New Project");
    ASSERT_NE(dialog, nullptr);
    ASSERT_TRUE(dialog->Active);
    press_ctrl_shortcut(ImGuiKey_N);
    EXPECT_FLOAT_EQ(hierarchy_height(), height);
    EXPECT_TRUE(dialog->Active);
}

TEST_F(EditorLayerTest, NewProjectRejectsInvalidNamesAndCancelKeepsTheCurrentProject) {
    ScriptProject project;
    auto& session = layer_->session();
    create_project(project.directory, "Existing");
    const auto original = session.project_file();
    ASSERT_EQ(layer_->registry().invoke("project.new", editor::EditorContext(session)), editor::OperatorResult::Pending);
    frame();
    frame();
    auto* dialog = ImGui::FindWindowByName("New Project");
    ASSERT_NE(dialog, nullptr);
    ImGui::ActivateItemByID(dialog->GetID("##name"));
    frame();
    ImGui::GetIO().AddInputCharactersUTF8("invalid/name");
    frame();
    const auto height = dialog->Size.y;
    ImGui::ActivateItemByID(dialog->GetID("###create"));
    frame(); // Submit.
    frame(); // Draw the inline error.
    frame(); // ImGui applies the new content size on the following frame.
    EXPECT_TRUE(dialog->Active);
    EXPECT_GT(dialog->Size.y, height);
    ImGui::ActivateItemByID(dialog->GetID("Cancel"));
    frame();
    EXPECT_EQ(ImGui::GetCurrentContext()->OpenPopupStack.Size, 0);
    EXPECT_EQ(session.project_file(), original);
}

TEST_F(EditorLayerTest, FolderPickerAndErrorReportingPreserveTheActiveDraft) {
    using namespace editor;
    ScriptProject project;
    auto& registry = layer_->registry();
    auto& interaction = registry.interaction();
    int calls = 0;
    interaction.files.pick_folder = [&](const auto&) -> std::optional<std::filesystem::path> {
        if (++calls == 1) throw std::runtime_error("Picker error");
        return project.directory;
    };
    ASSERT_EQ(registry.invoke("project.new", registry.context(), NewProjectParams{ {}, "My Project" }), OperatorResult::Pending);
    frame();
    frame();
    auto* dialog = ImGui::FindWindowByName("New Project");
    ASSERT_NE(dialog, nullptr);
    ImGui::ActivateItemByID(dialog->GetID("###browse_directory"));
    frame();
    interaction.report_error("A separate plugin failed");
    frame();
    ASSERT_EQ(ImGui::GetCurrentContext()->OpenPopupStack.Size, 1);
    EXPECT_EQ(ImGui::GetCurrentContext()->OpenPopupStack[0].Window, dialog);
    ImGui::ActivateItemByID(dialog->GetID("###browse_directory"));
    frame();
    EXPECT_EQ(calls, 2);
    ImGui::ActivateItemByID(dialog->GetID("###create"));
    frame();
    EXPECT_TRUE(registry.pending_operator().empty());
    EXPECT_EQ(layer_->session().project_file(), project.directory / "My Project.vproj");
    interaction.report_error("Standalone error");
    frame();
    frame();
    auto* error = ImGui::FindWindowByName("Operation Failed");
    ASSERT_NE(error, nullptr);
    EXPECT_TRUE(error->Active);
    ImGui::ActivateItemByID(error->GetID("OK"));
    frame();
    EXPECT_EQ(ImGui::GetCurrentContext()->OpenPopupStack.Size, 0);
}

TEST_F(EditorLayerTest, BuildSettingsReloadsSavedValuesAfterCancelAndStaysOpenOnSaveFailure) {
    ScriptProject project;
    auto& context = layer_->session();
    create_project(project.directory, "Build Settings");
    const auto scene = context.assets_directory() / "main.vscene";
    const auto output = project.directory / "release";
    context.document().save_scene_as(scene);
    context.set_build_info({ .open_scene = "assets/main.vscene", .build_dir = output });
    frame();

    const auto open_settings = [&] {
        click({ 15.0f, ImGui::GetFontSize() * 0.5f });
        ASSERT_EQ(ImGui::GetCurrentContext()->OpenPopupStack.Size, 1);
        auto* menu = ImGui::GetCurrentContext()->OpenPopupStack[0].Window;
        ASSERT_NE(menu, nullptr);
        ImGui::ActivateItemByID(menu->GetID("###project.build_settings"));
        frame();
    };
    open_settings();
    auto* dialog = ImGui::FindWindowByName("Build Settings");
    ASSERT_NE(dialog, nullptr);
    ASSERT_TRUE(dialog->Active);

    ImGui::ActivateItemByID(dialog->GetID("###reset_output"));
    frame();
    ImGui::ActivateItemByID(dialog->GetID("Cancel"));
    frame();
    ASSERT_EQ(ImGui::GetCurrentContext()->OpenPopupStack.Size, 0);

    open_settings();
    ASSERT_TRUE(dialog->Active);
    ImGui::ActivateItemByID(dialog->GetID("###save"));
    frame();
    ASSERT_EQ(ImGui::GetCurrentContext()->OpenPopupStack.Size, 0);
    ASSERT_TRUE(context.project_info().build_info);
    EXPECT_EQ(context.project_info().build_info->build_dir, output);

    open_settings();
    ImGui::ActivateItemByID(dialog->GetID("###reset_output"));
    frame();
    ImGui::ActivateItemByID(dialog->GetID("###save"));
    frame();
    ASSERT_EQ(ImGui::GetCurrentContext()->OpenPopupStack.Size, 0);
    EXPECT_TRUE(context.project_info().build_info->build_dir.empty());

    ASSERT_TRUE(std::filesystem::remove(scene));
    open_settings();
    ASSERT_TRUE(dialog->Active);
    ImGui::ActivateItemByID(dialog->GetID("###save"));
    frame();
    ASSERT_EQ(ImGui::GetCurrentContext()->OpenPopupStack.Size, 1);
    EXPECT_EQ(ImGui::GetCurrentContext()->OpenPopupStack[0].Window, dialog);
}

TEST_F(EditorLayerTest, BuildSettingsCannotSaveWithoutASceneOrDuringPlay) {
    ScriptProject project;
    auto& session = layer_->session();
    create_project(project.directory, "Settings");
    auto open = [&] {
        auto& registry = layer_->registry();
        EXPECT_EQ(registry.invoke("project.build_settings", editor::EditorContext(session)), editor::OperatorResult::Pending);
        frame();
        frame();
    };
    open();
    auto* dialog = ImGui::FindWindowByName("Build Settings");
    ASSERT_NE(dialog, nullptr);
    ImGui::ActivateItemByID(dialog->GetID("###save"));
    frame();
    EXPECT_TRUE(dialog->Active);
    EXPECT_FALSE(session.project_info().build_info);
    ImGui::ActivateItemByID(dialog->GetID("Cancel"));
    frame();
    ASSERT_EQ(ImGui::GetCurrentContext()->OpenPopupStack.Size, 0);

    session.document().save_scene_as(session.assets_directory() / "main.vscene");
    const auto output = project.directory / "release";
    session.set_build_info({ .open_scene = "assets/main.vscene", .build_dir = output });
    open();
    ImGui::ActivateItemByID(dialog->GetID("###reset_output"));
    frame();
    layer_->play();
    ImGui::ActivateItemByID(dialog->GetID("###save"));
    frame();
    EXPECT_TRUE(layer_->registry().pending_operator().empty());
    ASSERT_EQ(ImGui::GetCurrentContext()->OpenPopupStack.Size, 0);
    EXPECT_EQ(session.project_info().build_info->build_dir, output);
}

TEST_F(EditorLayerTest, PlayDrivesLuaAndStopDestroysScriptsBeforeDiscardingScene) {
    ScriptProject project;
    create_project(project.directory, "Play");
    const auto edit = project.prepare(layer_->session());
    layer_->play();
    ASSERT_TRUE(layer_->session().playing());
    const auto runtime = layer_->session().selected_entity();
    EXPECT_FLOAT_EQ(runtime.get_component<vulcal::scene::TransformComponent>().translation_.x, 10.0f);
    RuntimeSceneObserver observer;
    frame();
    EXPECT_NEAR(runtime.get_component<vulcal::scene::TransformComponent>().translation_.x, 10.0f + 1.0f / 60.0f, 1e-5f);
    press_ctrl_shortcut(ImGuiKey_N);
    EXPECT_TRUE(layer_->session().playing());
    layer_->stop();
    EXPECT_FALSE(layer_->session().playing());
    EXPECT_NE(observer.output().find("Destroyed Entity at 999"), std::string::npos);
    EXPECT_EQ(layer_->session().selected_entity(), edit);
    EXPECT_FLOAT_EQ(edit.get_component<vulcal::scene::TransformComponent>().translation_.x, 0.0f);
    const auto output = observer.output();
    layer_->stop();
    EXPECT_EQ(observer.output(), output);
}

TEST_F(EditorLayerTest, PlayUsesProjectReflectionForLuaWithoutMutatingEditScene) {
    struct Health { float current_ = 80.0f; };
    ScriptProject project;
    auto& context = layer_->session();
    context.schema().component<Health>("game.health", "health")
            .property("current", &Health::current_, vulcal::reflect::Script{});
    create_project(project.directory, "Play");
    const auto edit = project.prepare(context);
    edit.add_component<Health>();
    std::ofstream(project.directory / "assets/lifecycle.lua") << R"(
        local hp = entity:get_component('health')
        function on_create() hp.current = hp.current - 5 end
        function on_update(dt) hp.current = hp.current - 1 end
    )";
    const auto revision = context.document().scene_revision();
    layer_->play();
    const auto runtime = context.selected_entity();
    ASSERT_TRUE(runtime.has_component<Health>());
    EXPECT_FLOAT_EQ(runtime.get_component<Health>().current_, 75);
    frame();
    EXPECT_FLOAT_EQ(runtime.get_component<Health>().current_, 74);
    layer_->stop();
    EXPECT_FLOAT_EQ(edit.get_component<Health>().current_, 80);
    EXPECT_EQ(context.document().scene_revision(), revision);
}

TEST_F(EditorLayerTest, DetachStopsPlayBeforeRuntimeSceneDisposal) {
    ScriptProject project;
    create_project(project.directory, "Play");
    project.prepare(layer_->session());
    layer_->play();
    RuntimeSceneObserver observer;
    layer_->on_detach();
    EXPECT_FALSE(layer_->session().playing());
    EXPECT_NE(observer.output().find("Destroyed Entity at 999"), std::string::npos);
}

TEST(EditorPlayLifecycle, LayerDestructionStopsScriptsWhileRuntimeEntitiesAreAlive) {
    ScriptProject project;
    RuntimeSceneObserver observer;
    {
        editor::EditorLayer layer;
        vulcal::asset::AssetManager assets;
        editor::ProjectSession projects(layer.session(), assets);
        projects.create(project.directory, "Play");
        project.prepare(layer.session());
        layer.play();
    }
    EXPECT_NE(observer.output().find("Destroyed Entity at 999"), std::string::npos);
}

TEST_F(EditorLayerTest, HistoryMenuToolbarAndShortcutsUseTheSameDocumentOperators) {
    using namespace editor;
    using namespace vulcal::scene;
    auto& registry = layer_->registry();
    auto& session = layer_->session();
    const EditorContext ctx(session);
    ASSERT_GE(registry.main_menus().size(), 4u);
    EXPECT_EQ(registry.main_menus()[1], "Edit");
    EXPECT_FALSE(registry.poll("edit.undo", ctx));
    EXPECT_EQ(registry.label("edit.undo", ctx), "Undo");
    const auto entity = session.document().create_entity();
    const auto id = entity.get_component<IDComponent>().id_;
    frame();
    EXPECT_EQ(registry.label("edit.undo", ctx), "Undo Create Entity");
    press_ctrl_shortcut(ImGuiKey_Z);
    EXPECT_FALSE(session.scene().find_by_id(id));
    EXPECT_EQ(registry.label("edit.redo", ctx), "Redo Create Entity");
    press_ctrl_shortcut(ImGuiKey_Z, true);
    EXPECT_TRUE(session.scene().find_by_id(id));
    auto* toolbar = ImGui::FindWindowByName("##EditorToolbar");
    ASSERT_NE(toolbar, nullptr);
    ImGui::ActivateItemByID(toolbar->GetID("###edit.undo"));
    frame();
    EXPECT_FALSE(session.scene().find_by_id(id));
    click({ 60, ImGui::GetFontSize() * 0.5f });
    frame();
    ASSERT_EQ(ImGui::GetCurrentContext()->OpenPopupStack.Size, 1);
    auto* menu = ImGui::GetCurrentContext()->OpenPopupStack[0].Window;
    ASSERT_NE(menu, nullptr);
    ImGui::ActivateItemByID(menu->GetID("###edit.redo"));
    frame();
    EXPECT_TRUE(session.scene().find_by_id(id));
    layer_->play();
    EXPECT_EQ(registry.execute("edit.undo", ctx), OperatorResult::Disabled);
    EXPECT_EQ(registry.execute("edit.redo", ctx), OperatorResult::Disabled);
    layer_->stop();
    EXPECT_TRUE(registry.poll("edit.undo", ctx));
}

TEST_F(EditorLayerTest, GizmoDragCommitsOnceAndEscapeWhileHeldPreservesRedo) {
    using namespace vulcal::scene;
    auto& session = layer_->session();
    auto& doc = session.document();
    const auto entity = session.scene().create_entity();
    session.select(entity);
    frame();
    const auto* window = ImGui::FindWindowByName("###window.viewport");
    ASSERT_NE(window, nullptr);
    // Project the origin into the viewport to grab the screen-space handle.
    const auto start = window->DC.CursorStartPos;
    const float width = window->WorkRect.Max.x - start.x;
    const float height = window->WorkRect.Max.y - start.y;
    const auto cam = editor::EditorCamera{}.data(width / height);
    const auto origin = cam.projection_ * cam.view_ * glm::vec4(0, 0, 0, 1);
    const float x = start.x + width * (1 + origin.x / origin.w) / 2;
    const float y = start.y + height * (1 - origin.y / origin.w) / 2;
    auto& io = ImGui::GetIO();
    auto drag = [&] {
        io.AddMousePosEvent(x, y);
        frame();
        io.AddMouseButtonEvent(0, true);
        frame();
        for (int i = 1; i <= 3; ++i) {
            io.AddMousePosEvent(x + 12 * i, y - 6 * i);
            frame();
        }
    };
    drag();
    const auto moved = entity.get_component<TransformComponent>();
    ASSERT_NE(moved, TransformComponent{});
    EXPECT_TRUE(doc.interacting());
    ASSERT_TRUE(layer_->registry().remove_plugin(editor::HistoryPlugin::id));
    EXPECT_TRUE(doc.interacting());
    layer_->registry().add_plugin<editor::HistoryPlugin>();
    io.AddMouseButtonEvent(0, false);
    frame();
    EXPECT_EQ(doc.undo_label(), "Move Entity");
    ASSERT_TRUE(doc.undo());
    EXPECT_EQ(entity.get_component<TransformComponent>(), TransformComponent{});
    EXPECT_FALSE(doc.can_undo());
    drag();
    ASSERT_TRUE(doc.interacting());
    io.AddKeyEvent(ImGuiKey_Escape, true);
    frame();
    io.AddKeyEvent(ImGuiKey_Escape, false);
    io.AddMousePosEvent(x + 55, y);
    frame();
    io.AddMouseButtonEvent(0, false);
    frame();
    EXPECT_EQ(entity.get_component<TransformComponent>(), TransformComponent{});
    EXPECT_FALSE(doc.scene_dirty());
    ASSERT_TRUE(doc.redo());
    EXPECT_EQ(entity.get_component<TransformComponent>(), moved);
}

TEST_F(EditorLayerTest, TextInputConsumesUndoWithoutDeletingTheEntity) {
    using namespace vulcal::scene;
    auto& session = layer_->session();
    const auto entity = session.document().create_entity();
    frame();
    const auto* inspector = ImGui::FindWindowByName("###window.inspector");
    ASSERT_NE(inspector, nullptr);
    click({ inspector->DC.CursorStartPos.x + 42, inspector->DC.CursorStartPos.y + ImGui::GetFrameHeight() * 0.5f });
    auto& io = ImGui::GetIO();
    ASSERT_TRUE(io.WantTextInput);
    io.AddInputCharactersUTF8("X");
    frame();
    EXPECT_NE(entity.get_component<TagComponent>().name_, "Entity");
    press_ctrl_shortcut(ImGuiKey_Z);
    ASSERT_EQ(session.selected_entity(), entity);
    EXPECT_EQ(entity.get_component<TagComponent>().name_, "Entity");
    EXPECT_TRUE(io.WantTextInput);
    press_ctrl_shortcut(ImGuiKey_Z);
    ASSERT_EQ(session.selected_entity(), entity);
    EXPECT_TRUE(io.WantTextInput);
}

TEST_F(EditorLayerTest, SceneMenuStartsAndStopsPlay) {
    ASSERT_FALSE(layer_->session().has_project());
    ASSERT_TRUE(layer_->session().scene().registry().view<vulcal::scene::ScriptComponent>().empty());
    click({ 105.0f, ImGui::GetFontSize() * 0.5f });
    frame();
    ASSERT_EQ(ImGui::GetCurrentContext()->OpenPopupStack.Size, 1);
    const auto* menu = ImGui::GetCurrentContext()->OpenPopupStack[0].Window;
    ASSERT_NE(menu, nullptr);
    click({ menu->DC.CursorStartPos.x + 30.0f, menu->DC.CursorStartPos.y + ImGui::GetFontSize() * 0.5f });
    EXPECT_TRUE(layer_->session().playing());
    click({ 105.0f, ImGui::GetFontSize() * 0.5f });
    frame();
    ASSERT_EQ(ImGui::GetCurrentContext()->OpenPopupStack.Size, 1);
    menu = ImGui::GetCurrentContext()->OpenPopupStack[0].Window;
    ASSERT_NE(menu, nullptr);
    click({ menu->DC.CursorStartPos.x + 30.0f,
            menu->DC.CursorStartPos.y + ImGui::GetFontSize() * 0.5f + ImGui::GetTextLineHeightWithSpacing() });
    EXPECT_FALSE(layer_->session().playing());
}

struct ExtraTools {
    static constexpr auto id = "test.tools";
    int& runs_;

    void register_editor(editor::PluginRegistration& r) {
        r.add_operator({ "test.counter", "Count", {}, [this](const editor::EditorContext&) {
            ++runs_;
            return editor::OperatorResult::Finished;
        } });
        r.add_operator({ "test.broken", "Bad predicate",
            [](const editor::EditorContext&) -> bool { throw std::runtime_error("Failed to inspect selection"); },
            [](const editor::EditorContext&) { return editor::OperatorResult::Finished; } });
        r.menu("File", "test.broken");
        r.menu("File", "test.counter");
        r.bind(ImGuiMod_Ctrl | ImGuiKey_K, "test.counter");
    }
};

TEST_F(EditorLayerTest, PluginExtendsFileMenuAndKeymapAndCleansUpBothOnRemoval) {
    int runs = 0;
    auto& registry = layer_->registry();
    const auto count = registry.menus().size();
    registry.add_plugin<ExtraTools>(runs);
    frame();
    click({ 15.0f, ImGui::GetFontSize() * 0.5f });
    ASSERT_EQ(ImGui::GetCurrentContext()->OpenPopupStack.Size, 1);
    auto* menu = ImGui::GetCurrentContext()->OpenPopupStack[0].Window;
    ASSERT_NE(menu, nullptr);
    ImGui::ActivateItemByID(menu->GetID("###test.counter"));
    frame();
    EXPECT_EQ(runs, 1);
    frame();
    press_ctrl_shortcut(ImGuiKey_K);
    EXPECT_EQ(runs, 2);
    EXPECT_TRUE(registry.remove_plugin(ExtraTools::id));
    EXPECT_EQ(registry.menus().size(), count);
    EXPECT_EQ(registry.find("test.counter"), nullptr);
    press_ctrl_shortcut(ImGuiKey_K);
    EXPECT_EQ(runs, 2);
}

TEST_F(EditorLayerTest, SceneShortcutsUseDocumentAndRecheckPlayAndProjectState) {
    using namespace editor;
    ScriptProject project;
    auto& session = layer_->session();
    const EditorContext ctx(session);
    auto& registry = layer_->registry();
    EXPECT_EQ(registry.execute("scene.save", ctx), OperatorResult::Disabled);
    create_project(project.directory, "Operators");
    session.document().save_scene_as(session.assets_directory() / "level.vscene");
    frame();
    session.document().create_entity();
    ASSERT_TRUE(session.document().scene_dirty());
    press_ctrl_shortcut(ImGuiKey_S);
    EXPECT_FALSE(session.document().scene_dirty());
    EXPECT_EQ(registry.execute("scene.play", ctx), OperatorResult::Finished);
    EXPECT_EQ(registry.execute("scene.new", ctx), OperatorResult::Disabled);
    EXPECT_EQ(registry.execute("project.open", ctx), OperatorResult::Disabled);
    EXPECT_EQ(registry.execute("scene.save", ctx), OperatorResult::Disabled);
    EXPECT_EQ(registry.execute("scene.stop", ctx), OperatorResult::Finished);
    EXPECT_TRUE(registry.poll("scene.save", ctx));
}

TEST_F(EditorLayerTest, ToolbarCentersTheProjectIconInsideItsSquareButton) {
    const auto* toolbar = ImGui::FindWindowByName("##EditorToolbar");
    ASSERT_NE(toolbar, nullptr);
    // Inspect the actual Lucide glyph quad in the first button, not its advance width.
    const auto start = toolbar->DC.CursorStartPos;
    const float side = toolbar->Size.y - 2 * toolbar->WindowPadding.y;
    const auto text = ImGui::GetColorU32(ImGuiCol_Text);
    ImRect glyph{ start.x + side, start.y + side, start.x, start.y };
    for (const auto& vertex: toolbar->DrawList->VtxBuffer) {
        if (vertex.col == text && vertex.pos.x < start.x + side) glyph.Add(vertex.pos);
    }
    ASSERT_FALSE(glyph.IsInverted());
    EXPECT_NEAR(glyph.GetCenter().x, start.x + side * 0.5f, 0.75f);
    EXPECT_NEAR(glyph.GetCenter().y, start.y + side * 0.5f, 0.75f);
}

TEST_F(EditorLayerTest, ToolbarReservesWorkspaceBoundsAndDispatchesTheSamePlayAndEditOperators) {
    auto* toolbar = ImGui::FindWindowByName("##EditorToolbar");
    auto* status = ImGui::FindWindowByName("##EditorStatus");
    auto* viewport = ImGui::FindWindowByName("###window.viewport");
    ASSERT_NE(toolbar, nullptr);
    ASSERT_NE(status, nullptr);
    ASSERT_NE(viewport, nullptr);
    EXPECT_GE(viewport->Pos.y, toolbar->Pos.y + toolbar->Size.y);
    EXPECT_LE(viewport->Pos.y + viewport->Size.y, status->Pos.y);
    auto press = [&](const char* id) {
        ImGui::ActivateItemByID(toolbar->GetID(id));
        frame();
    };
    auto& session = layer_->session();
    const auto revision = session.document().scene_revision();
    press("###scene.play");
    ASSERT_TRUE(session.playing());
    press("###entity.create");
    EXPECT_FALSE(session.selected_entity());
    EXPECT_EQ(session.document().scene_revision(), revision);
    press("###scene.stop");
    ASSERT_FALSE(session.playing());
    press("###entity.create");
    EXPECT_TRUE(session.selected_entity());
    EXPECT_EQ(session.document().scene_revision(), revision + 1);
}

// Keep clipboard assertions local to the test, even under a desktop display.
struct ConsoleClipboard {
    ImGuiPlatformIO& platform = ImGui::GetPlatformIO();
    decltype(platform.Platform_SetClipboardTextFn) previous = platform.Platform_SetClipboardTextFn;
    void* data = platform.Platform_ClipboardUserData;
    std::string text;
    ConsoleClipboard() {
        platform.Platform_ClipboardUserData = &text;
        platform.Platform_SetClipboardTextFn = [](ImGuiContext* gui, const char* value) {
            *static_cast<std::string*>(gui->PlatformIO.Platform_ClipboardUserData) = value;
        };
    }
    ~ConsoleClipboard() {
        platform.Platform_SetClipboardTextFn = previous;
        platform.Platform_ClipboardUserData = data;
    }
};

TEST_F(EditorLayerTest, PreferencesOpenByShortcutEditNativePropertiesAndSurviveWorkspaceSwitchButNotRestart) {
    using namespace editor;
    ScriptProject settings;
    auto& registry = layer_->registry();
    registry.preferences().initialize(settings.directory);
    registry.workspace().initialize(settings.directory);
    ASSERT_FALSE(ImGui::FindWindowByName("###editor.preferences"));
    press_ctrl_shortcut(ImGuiKey_Comma);
    auto* window = ImGui::FindWindowByName("###editor.preferences");
    ASSERT_NE(window, nullptr);
    ASSERT_TRUE(window->Active);
    EXPECT_EQ(window->DockId, 0u);
    EXPECT_TRUE(window->Flags & ImGuiWindowFlags_NoSavedSettings);
    ASSERT_EQ(window->DC.ChildWindows.size(), 2);
    auto* contents = window->DC.ChildWindows.back();
    const auto section = contents->GetID("vulcal.viewport");
    ImGui::ActivateItemByID(ImHashStr("##value", 0, ImHashStr("invert_y", 0, section)));
    frame();
    frame();
    EXPECT_TRUE(registry.context().preferences().get<CameraPreferences>().invert_y_);
    EXPECT_TRUE(registry.preferences().dirty());
    EXPECT_FALSE(layer_->session().document().scene_dirty());
    EXPECT_FALSE(layer_->session().document().can_undo());
    ImGui::ActivateItemByID(ImHashStr(ICON_LC_ROTATE_CCW "  Reset Section", 0, section));
    frame();
    frame();
    EXPECT_FALSE(registry.preferences().get<CameraPreferences>().invert_y_);
    registry.preferences().set(CameraPreferences{ .move_speed_ = 12 });
    registry.workspace().request({ WorkspaceAction::Duplicate, {}, "Debug" });
    frame();
    frame();
    EXPECT_TRUE(window->Active);
    EXPECT_EQ(registry.preferences().get<CameraPreferences>().move_speed_, 12);
    application_.reset(); // Shutdown must flush even before the debounce expires.
    const auto layout = WorkspaceStorage(settings.directory).load("layout");
    EXPECT_FALSE(layout.layout_.contains("editor.preferences"));
    EXPECT_FALSE(layout.plugins_.at("vulcal.viewport")["data"]["move_speed"]);
    start_layer(settings.directory);
    EXPECT_FALSE(ImGui::FindWindowByName("###editor.preferences"));
    EXPECT_EQ(layer_->registry().preferences().get<CameraPreferences>().move_speed_, 12);
    EXPECT_EQ(layer_->registry().workspace().active().name_, "Debug");
    application_.reset();
}

TEST_F(EditorLayerTest, PreferencesSearchUsesPropertyLabelsAndHandlesPluginRemovalWhileOpen) {
    using namespace editor;
    auto& registry = layer_->registry();
    press_key(ImGuiKey_F3);
    ImGui::GetIO().AddInputCharactersUTF8("edit.preferences");
    frame();
    press_key(ImGuiKey_Enter);
    auto* window = ImGui::FindWindowByName("###editor.preferences");
    ASSERT_NE(window, nullptr);
    ASSERT_TRUE(window->Active);
    click({ window->DC.CursorStartPos.x + 20, window->DC.CursorStartPos.y + 10 });
    ImGui::GetIO().AddInputCharactersUTF8("SAVE delay");
    frame();
    press_key(ImGuiKey_Enter);
    ASSERT_EQ(window->DC.ChildWindows.size(), 2);
    auto* contents = window->DC.ChildWindows.back();
    const auto section = contents->GetID("vulcal.workspace");
    ImGui::ActivateItemByID(ImHashStr("##value", 0, ImHashStr("auto_save", 0, section)));
    frame();
    frame();
    EXPECT_FALSE(registry.preferences().get<WorkspacePreferences>().auto_save_);
    EXPECT_TRUE(registry.remove_plugin(WorkspacePlugin::id));
    frame();
    EXPECT_TRUE(window->Active);
    EXPECT_FALSE(registry.preferences().find<WorkspacePreferences>());
    EXPECT_FALSE(registry.add_plugin<WorkspacePlugin>().preferences_.auto_save_);
    frame();
    press_key(ImGuiKey_Escape);
    EXPECT_FALSE(window->Active);
    EXPECT_TRUE(registry.remove_plugin(PreferencesPlugin::id));
    EXPECT_FALSE(registry.find(PreferencesPlugin::command));
    EXPECT_TRUE(registry.preferences().find<CameraPreferences>());
}

TEST_F(EditorLayerTest, PreferencesRemainAccessibleWhenTheEditorSwitchesToCompactLayout) {
    press_ctrl_shortcut(ImGuiKey_Comma);
    auto* window = ImGui::FindWindowByName("###editor.preferences");
    ASSERT_NE(window, nullptr);
    auto* host = application_->get_window().handle();
    ASSERT_TRUE(SDL_SetWindowSize(host, 500, 520));
    ASSERT_TRUE(SDL_SyncWindow(host));
    frame();
    frame();
    frame();
    EXPECT_TRUE(window->Active);
    EXPECT_EQ(window->DC.ChildWindows.size(), 1);
    EXPECT_GE(window->Pos.x, 0);
    EXPECT_GE(window->Pos.y, 0);
    EXPECT_LE(window->Pos.x + window->Size.x, 500);
    EXPECT_LE(window->Pos.y + window->Size.y, 520);
    click({ window->DC.CursorStartPos.x + 20, window->DC.CursorStartPos.y + 10 });
    EXPECT_TRUE(ImGui::GetIO().WantTextInput);
}

TEST_F(EditorLayerTest, ConsolePreferencesApplyWhenClosedWithoutChangingFilters) {
    using namespace editor;
    auto& registry = layer_->registry();
    const auto ctx = registry.context();
    ConsoleClipboard clipboard;
    registry.execute("console.clear", ctx);
    registry.execute("console.timestamps", ctx);
    for (int i = 0; i < 70; ++i) spdlog::info("row {}", i);
    EXPECT_THROW(registry.preferences().set(ConsolePreferences{ 0 }), std::invalid_argument);
    registry.preferences().set(ConsolePreferences{ 64 });
    ASSERT_EQ(registry.execute("console.copy", ctx), OperatorResult::Finished);
    EXPECT_TRUE(clipboard.text.starts_with("[info] row 6\n"));
    registry.preferences().reset(ConsolePlugin::id);
    EXPECT_EQ(registry.preferences().get<ConsolePreferences>().max_entries_, 2048u);
    EXPECT_FALSE(registry.checked("console.timestamps", ctx));
    EXPECT_FALSE(registry.workspace().is_open("console"));
}

TEST_F(EditorLayerTest, ConsoleDocksAtTheBottomAndFollowsWorkspaceVisibilityAndSearch) {
    using namespace editor;
    auto& registry = layer_->registry();
    auto& ws = registry.workspace();
    const auto ctx = registry.context();
    const auto* viewport = ImGui::FindWindowByName("###window.viewport");
    const auto full_height = viewport->Size.y;
    ASSERT_FALSE(ws.is_open("console"));
    ws.request({ WorkspaceAction::Duplicate, {}, "Debug" });
    frame();
    const auto debug = ws.active().id_;
    press_ctrl_shortcut(ImGuiKey_GraveAccent);
    ASSERT_TRUE(ws.is_open("console"));
    const auto* console = ImGui::FindWindowByName("###window.console");
    ASSERT_NE(console, nullptr);
    EXPECT_NE(console->DockId, 0u);
    EXPECT_GE(console->Pos.y, viewport->Pos.y + viewport->Size.y);
    EXPECT_LT(viewport->Size.y, full_height);
    const auto dock = console->DockId;
    registry.execute("console.clear", ctx);
    spdlog::info("[core] normal");
    spdlog::warn("[script] pending");
    spdlog::error("[script] load failed\nline 2");
    ConsoleClipboard clipboard;
    click({ console->DC.CursorStartPos.x + 36, console->DC.CursorStartPos.y + ImGui::GetFrameHeight() * 0.5f });
    ImGui::GetIO().AddInputCharactersUTF8("SCRIPT");
    frame();
    press_key(ImGuiKey_Enter);
    EXPECT_TRUE(ws.dirty());
    registry.execute("console.timestamps", ctx);
    EXPECT_EQ(registry.execute("console.copy", ctx), OperatorResult::Finished);
    EXPECT_EQ(clipboard.text, "[warning] [script] pending\n[error] [script] load failed\nline 2");
    ws.request({ WorkspaceAction::Switch, "layout" });
    frame();
    frame();
    EXPECT_FALSE(console->Active);
    EXPECT_EQ(viewport->Size.y, full_height);
    registry.execute("console.copy", ctx);
    EXPECT_TRUE(clipboard.text.contains("[core] normal"));
    ws.request({ WorkspaceAction::Switch, debug });
    frame();
    frame();
    EXPECT_TRUE(console->Active);
    EXPECT_EQ(console->DockId, dock);
    registry.execute("console.copy", ctx);
    EXPECT_EQ(clipboard.text, "[warning] [script] pending\n[error] [script] load failed\nline 2");
    ASSERT_FALSE(console->DC.ChildWindows.empty());
    const auto* list = console->DC.ChildWindows.front();
    click({ list->Pos.x + 25, list->Pos.y + 10 });
    press_ctrl_shortcut(ImGuiKey_C);
    EXPECT_EQ(clipboard.text, "[warning] [script] pending");
    ASSERT_TRUE(registry.remove_plugin(ConsolePlugin::id));
    frame();
    frame();
    EXPECT_FALSE(console->Active);
    EXPECT_FALSE(registry.find("view.console"));
    EXPECT_EQ(viewport->Size.y, full_height);
}

TEST_F(EditorLayerTest, ConsoleCapturesLuaDuringPlayEvenWhileClosed) {
    using namespace editor;
    ScriptProject project;
    create_project(project.directory, "Play");
    project.prepare(layer_->session());
    std::ofstream(project.directory / "assets/lifecycle.lua") << R"(
        function on_create() Log.warn('script_started') end
        function on_destroy() Log.error('script_stopped') end
    )";
    auto& registry = layer_->registry();
    const auto ctx = registry.context();
    ASSERT_FALSE(registry.workspace().is_open("console"));
    ConsoleClipboard clipboard;
    registry.execute("console.clear", ctx);
    layer_->play();
    ASSERT_EQ(registry.execute("console.copy", ctx), OperatorResult::Finished);
    EXPECT_TRUE(clipboard.text.contains("[warning] script_started"));
    ASSERT_EQ(registry.execute("console.clear", ctx), OperatorResult::Finished);
    EXPECT_FALSE(registry.poll("console.copy", ctx));
    layer_->stop();
    ASSERT_EQ(registry.execute("view.console", ctx), OperatorResult::Finished);
    frame();
    frame();
    ASSERT_EQ(registry.execute("console.copy", ctx), OperatorResult::Finished);
    EXPECT_TRUE(clipboard.text.contains("[error] script_stopped"));
    EXPECT_FALSE(clipboard.text.contains("script_started"));
    EXPECT_TRUE(ImGui::FindWindowByName("###window.console")->Active);
}

TEST_F(EditorLayerTest, ConsoleAutoScrollFollowsNewMessagesButDoesNotInterruptReading) {
    using namespace editor;
    auto& registry = layer_->registry();
    const auto ctx = registry.context();
    registry.execute("console.clear", ctx);
    registry.execute("view.console", ctx);
    for (int i = 0; i < 30; ++i) spdlog::info("line {}", i);
    frame();
    frame();
    frame();
    const auto* console = ImGui::FindWindowByName("###window.console");
    ASSERT_FALSE(console->DC.ChildWindows.empty());
    auto* list = console->DC.ChildWindows.front();
    ASSERT_GT(list->ScrollMax.y, 100);
    EXPECT_NEAR(list->Scroll.y, list->ScrollMax.y, 1);
    ImGui::SetScrollY(list, 0);
    frame();
    spdlog::warn("new while reading");
    frame();
    frame();
    EXPECT_EQ(list->Scroll.y, 0);
    registry.execute("console.auto_scroll", ctx);
    frame();
    registry.execute("console.auto_scroll", ctx);
    frame();
    frame();
    EXPECT_NEAR(list->Scroll.y, list->ScrollMax.y, 1);
}

struct BottomTools {
    static constexpr auto id = "test.bottom_tools";
    void register_editor(editor::PluginRegistration& r) {
        r.window({ "more_tools", "More Tools", editor::DockArea::Bottom });
    }
};

TEST_F(EditorLayerTest, LateBottomToolsShareADockAndPreserveSidePanels) {
    using namespace editor;
    auto& registry = layer_->registry();
    ASSERT_TRUE(registry.remove_plugin(ConsolePlugin::id));
    registry.workspace().reset_layout();
    frame();
    frame();
    const auto* inspector = ImGui::FindWindowByName("###window.inspector");
    const auto right = inspector->DockId;
    const auto size = inspector->Size;
    registry.add_plugin<ConsolePlugin>();
    registry.workspace().set_open("console", true);
    frame();
    frame();
    const auto* console = ImGui::FindWindowByName("###window.console");
    ASSERT_NE(console, nullptr);
    EXPECT_NE(console->DockId, 0u);
    EXPECT_EQ(inspector->DockId, right);
    EXPECT_EQ(inspector->Size.x, size.x);
    EXPECT_EQ(inspector->Size.y, size.y);
    EXPECT_GE(console->Pos.y, ImGui::FindWindowByName("###window.viewport")->Pos.y + 100);
    const auto bottom = console->DockId;
    registry.add_plugin<BottomTools>();
    frame();
    frame();
    const auto* other = ImGui::FindWindowByName("###window.more_tools");
    ASSERT_NE(other, nullptr);
    EXPECT_EQ(other->DockId, bottom);
    EXPECT_EQ(console->DockId, bottom);
}

struct WorkspaceTools {
    static constexpr auto id = "test.workspace_tools";
    int& runs_;
    int& inspector_calls_;
    void register_editor(editor::PluginRegistration& r) {
        using namespace editor;
        r.window({ .id_ = "tools", .title_ = "Scene Tools", .dock_ = DockArea::Left, .default_open_ = false });
        r.panel({ "tools.main", "tools", Region::Content, [](UILayout& ui, const EditorContext&) {
            ui.action("tools.count");
        } });
        r.panel({ .id_ = "tools.selection", .window_ = "inspector", .region_ = Region::Content,
            .draw_ = [this](UILayout& ui, const EditorContext& ctx) {
                ++inspector_calls_;
                EXPECT_EQ(ctx.target_entity(), ctx.session().selected_entity());
                ui.button("Edit selection");
                EXPECT_EQ(bool(ImGui::GetItemFlags() & ImGuiItemFlags_Disabled), ctx.session().playing());
            }, .title_ = "Selection tools", .poll_ = [](const EditorContext& ctx) { return bool(ctx.target_entity()); } });
        r.add_operator({ "tools.count", "Count", {}, [this](const EditorContext&) {
            ++runs_;
            return OperatorResult::Finished;
        } });
        r.toolbar("tools.count", ToolbarGroup::Right);
    }
};

TEST_F(EditorLayerTest, RuntimePluginExtendsInspectorAndToolbarAndJoinsAnExistingDockWithoutReset) {
    int runs = 0, inspector_calls = 0;
    auto& registry = layer_->registry();
    const editor::EditorContext context(layer_->session());
    auto* hierarchy = ImGui::FindWindowByName("###window.hierarchy");
    ASSERT_NE(hierarchy, nullptr);
    const auto dock = hierarchy->DockId;
    ASSERT_NE(dock, 0u);
    auto& workspace = registry.workspace();
    const auto toolbar_count = registry.toolbar().size();
    registry.add_plugin<WorkspaceTools>(runs, inspector_calls);
    frame();
    EXPECT_EQ(inspector_calls, 0);
    EXPECT_FALSE(registry.checked("view.tools", context));
    EXPECT_EQ(ImGui::FindWindowByName("###window.tools"), nullptr);
    layer_->session().document().create_entity();
    auto* toolbar = ImGui::FindWindowByName("##EditorToolbar");
    ASSERT_NE(toolbar, nullptr);
    ImGui::ActivateItemByID(toolbar->GetID("###tools.count"));
    frame();
    EXPECT_EQ(runs, 1);
    EXPECT_EQ(inspector_calls, 1);
    layer_->play();
    frame();
    EXPECT_EQ(inspector_calls, 2);
    layer_->stop();
    registry.execute("view.tools", context);
    frame();
    frame();
    auto* tools = ImGui::FindWindowByName("###window.tools");
    ASSERT_NE(tools, nullptr);
    EXPECT_EQ(tools->DockId, dock);
    EXPECT_EQ(hierarchy->DockId, dock);
    EXPECT_TRUE(tools->DockTabIsVisible);
    EXPECT_TRUE(registry.checked("view.tools", context));
    workspace.set_open("tools", false);
    frame();
    frame();
    EXPECT_TRUE(hierarchy->DockTabIsVisible);
    workspace.set_open("tools", true);
    frame();
    frame();
    EXPECT_TRUE(tools->DockTabIsVisible);
    const auto calls = inspector_calls;
    ASSERT_TRUE(registry.remove_plugin(WorkspaceTools::id));
    frame();
    EXPECT_EQ(inspector_calls, calls);
    EXPECT_FALSE(tools->Active);
    EXPECT_EQ(registry.toolbar().size(), toolbar_count);
    EXPECT_FALSE(registry.find("view.tools"));
    EXPECT_FALSE(registry.find("tools.count"));
}

TEST_F(EditorLayerTest, CompactTabsDoNotOverwriteNormalDockingOrClosedWindows) {
    auto& workspace = layer_->registry().workspace();
    auto* hierarchy = ImGui::FindWindowByName("###window.hierarchy");
    auto* viewport = ImGui::FindWindowByName("###window.viewport");
    ASSERT_NE(hierarchy, nullptr);
    ASSERT_NE(viewport, nullptr);
    const auto dock = hierarchy->DockId;
    const auto width = hierarchy->Size.x;
    auto resize = [&](int x, int y) {
        auto* window = application_->get_window().handle();
        ASSERT_TRUE(SDL_SetWindowSize(window, x, y));
        ASSERT_TRUE(SDL_SyncWindow(window));
        frame();
        frame();
        frame();
    };
    workspace.set_open("inspector", false);
    resize(540, 550);
    auto* compact = ImGui::FindWindowByName("##CompactWorkspace");
    ASSERT_NE(compact, nullptr);
    EXPECT_TRUE(compact->Active);
    EXPECT_FALSE(hierarchy->Active);
    EXPECT_FALSE(viewport->Active);
    EXPECT_FALSE(workspace.is_open("inspector"));
    const std::string saved = ImGui::SaveIniSettingsToMemory();
    EXPECT_EQ(saved.find("##CompactWorkspace"), std::string::npos);
    EXPECT_EQ(saved.find("inspector=0"), std::string::npos);
    resize(1000, 700);
    EXPECT_FALSE(compact->Active);
    EXPECT_TRUE(hierarchy->Active);
    EXPECT_TRUE(viewport->Active);
    EXPECT_EQ(hierarchy->DockId, dock);
    EXPECT_EQ(hierarchy->Size.x, width);
    EXPECT_FALSE(workspace.is_open("inspector"));
}

TEST_F(EditorLayerTest, WorkspaceTabsAndSearchUseTheSameDraftsAndDispatchAfterConfirmation) {
    using namespace editor;
    auto& registry = layer_->registry();
    auto& ws = registry.workspace();
    press_key(ImGuiKey_F3);
    ImGui::GetIO().AddInputCharactersUTF8("workspace.duplicate");
    frame();
    press_key(ImGuiKey_Enter);
    ASSERT_EQ(registry.pending_operator(), "workspace.duplicate");
    auto* dialog = ImGui::FindWindowByName("Duplicate Workspace");
    ASSERT_NE(dialog, nullptr);
    ASSERT_TRUE(dialog->Active);
    press_ctrl_shortcut(ImGuiKey_A);
    ImGui::GetIO().AddInputCharactersUTF8("Debug");
    frame();
    ImGui::ActivateItemByID(dialog->GetID("Duplicate"));
    frame();
    ASSERT_TRUE(ws.busy());
    EXPECT_EQ(ws.active().name_, "Layout");
    frame();
    frame();
    ASSERT_EQ(ws.active().name_, "Debug");
    const auto debug = ws.active().id_;
    // The inactive tab's menu must not silently redirect to the current tab.
    click({ 215, 11 }, ImGuiMouseButton_Right);
    frame();
    auto& popups = ImGui::GetCurrentContext()->OpenPopupStack;
    ASSERT_EQ(popups.Size, 1);
    ASSERT_NE(popups[0].Window, nullptr);
    ImGui::ActivateItemByID(popups[0].Window->GetID("###workspace.rename"));
    frame();
    frame();
    ASSERT_EQ(registry.pending_operator(), "workspace.rename");
    press_ctrl_shortcut(ImGuiKey_A);
    ImGui::GetIO().AddInputCharactersUTF8("Modeling");
    frame();
    EXPECT_EQ(registry.confirm_operator(), OperatorResult::Finished);
    frame();
    frame();
    EXPECT_EQ(ws.active().id_, debug);
    EXPECT_EQ(ws.catalog().find("layout")->name_, "Modeling");
    click({ 215, 11 });
    frame();
    EXPECT_EQ(ws.active().id_, "layout");
    ASSERT_TRUE(registry.remove_plugin(WorkspacePlugin::id));
    frame();
    click({ 215, 11 }, ImGuiMouseButton_Right);
    EXPECT_TRUE(popups.empty());
    EXPECT_EQ(ws.catalog().entries_.size(), 2);
}

TEST_F(EditorLayerTest, WorkspaceAddMenuOpensANewDraftAndCancelKeepsTheLayout) {
    auto& registry = layer_->registry();
    click({ 268, 11 });
    frame();
    auto& popups = ImGui::GetCurrentContext()->OpenPopupStack;
    ASSERT_EQ(popups.Size, 1);
    ASSERT_NE(popups[0].Window, nullptr);
    ImGui::ActivateItemByID(popups[0].Window->GetID("###workspace.new"));
    frame();
    frame();
    ASSERT_EQ(registry.pending_operator(), "workspace.new");
    ASSERT_EQ(popups.Size, 1);
    EXPECT_EQ(popups[0].Window, ImGui::FindWindowByName("New Workspace"));
    registry.cancel_operator();
    frame();
    EXPECT_TRUE(popups.empty());
    EXPECT_EQ(registry.workspace().catalog().entries_.size(), 1);
}

TEST_F(EditorLayerTest, WorkspaceChangesWaitUntilTheDockDragHasEnded) {
    auto& ws = layer_->registry().workspace();
    const auto* hierarchy = ImGui::FindWindowByName("###window.hierarchy");
    auto& io = ImGui::GetIO();
    io.AddMousePosEvent(hierarchy->Pos.x + 54, hierarchy->Pos.y + 10);
    io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    frame();
    io.AddMousePosEvent(hierarchy->Pos.x + 100, hierarchy->Pos.y + 80);
    frame();
    ws.request({ editor::WorkspaceAction::New, {}, "Clean" });
    frame();
    EXPECT_TRUE(ws.busy());
    EXPECT_EQ(ws.active().name_, "Layout");
    io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    frame();
    frame();
    frame();
    EXPECT_FALSE(ws.busy());
    EXPECT_EQ(ws.active().name_, "Clean");
}

TEST_F(EditorLayerTest, WorkspaceSwitchRestoresDockingVisibilityAndViewportToolsWithoutTouchingTheScene) {
    using namespace editor;
    using enum WorkspaceAction;
    auto& registry = layer_->registry();
    auto& workspace = registry.workspace();
    auto& session = layer_->session();
    const auto ctx = registry.context();
    const auto entity = session.document().create_entity();
    const auto* inspector = ImGui::FindWindowByName("###window.inspector");
    const auto right = inspector->DockId;
    const auto left = ImGui::FindWindowByName("###window.hierarchy")->DockId;
    ASSERT_NE(left, right);
    const auto change = [&](WorkspaceRequest request) {
        workspace.request(std::move(request));
        frame();
        frame();
        ASSERT_FALSE(workspace.busy());
    };
    change({ Duplicate, {}, "Debug" });
    const auto debug = workspace.active().id_;
    ASSERT_NE(debug, "layout");
    ImGui::DockBuilderDockWindow(inspector->Name, left);
    workspace.set_open("hierarchy", false);
    frame();
    frame();
    ASSERT_EQ(inspector->DockId, left);
    workspace.flush();
    registry.execute("viewport.rotate", ctx);
    EXPECT_TRUE(workspace.dirty());
    registry.execute("viewport.toggle_space", ctx);
    registry.execute("view.debug_lines", ctx);
    change({ Switch, "layout" });
    EXPECT_EQ(inspector->DockId, right);
    EXPECT_TRUE(workspace.is_open("hierarchy"));
    EXPECT_TRUE(registry.checked("viewport.translate", ctx));
    EXPECT_TRUE(registry.checked("viewport.toggle_space", ctx));
    EXPECT_TRUE(registry.checked("view.debug_lines", ctx));
    change({ Switch, debug });
    EXPECT_EQ(inspector->DockId, left);
    EXPECT_FALSE(workspace.is_open("hierarchy"));
    EXPECT_TRUE(registry.checked("viewport.rotate", ctx));
    EXPECT_FALSE(registry.checked("viewport.toggle_space", ctx));
    EXPECT_FALSE(registry.checked("view.debug_lines", ctx));
    registry.execute("view.reset_layout", ctx);
    frame();
    EXPECT_EQ(inspector->DockId, right);
    EXPECT_TRUE(workspace.is_open("hierarchy"));
    EXPECT_TRUE(registry.checked("viewport.rotate", ctx));
    change({ Reset, debug });
    EXPECT_TRUE(registry.checked("viewport.translate", ctx));
    EXPECT_TRUE(registry.checked("view.debug_lines", ctx));
    EXPECT_EQ(session.selected_entity(), entity);
    ASSERT_TRUE(session.document().undo());
    EXPECT_FALSE(session.document().can_undo());
    EXPECT_FALSE(session.document().scene_dirty());
}

TEST_F(EditorLayerTest, ProjectOpenRecallsItsWorkspaceAfterAnEditorSessionReload) {
    using namespace editor;
    ScriptProject settings, first, second;
    auto& registry = layer_->registry();
    auto& workspace = registry.workspace();
    workspace.initialize(settings.directory);
    create_project(first.directory, "First");
    const auto path = layer_->session().project_file();
    frame();
    workspace.request({ WorkspaceAction::New, {}, "Preview" });
    frame();
    const auto preview = workspace.active().id_;
    registry.execute("viewport.scale", registry.context());
    create_project(second.directory, "Second");
    frame();
    workspace.request({ WorkspaceAction::Switch, "layout" });
    frame();
    workspace.flush();
    EXPECT_EQ(WorkspaceStorage(settings.directory).catalog().projects_.size(), 2);
    application_.reset();
    start_layer(settings.directory);
    auto& restarted = layer_->registry();
    ASSERT_EQ(restarted.workspace().active().id_, "layout");
    ASSERT_EQ(restarted.execute("project.open", restarted.context(), FileParams{ path }), OperatorResult::Finished);
    frame();
    frame();
    EXPECT_EQ(restarted.workspace().active().id_, preview);
    EXPECT_TRUE(restarted.checked("viewport.scale", restarted.context()));
    application_.reset(); // Detach before the temporary settings directory is removed.
}

TEST_F(EditorLayerTest, VisibilityLivesOutsideTheBackendLayoutAndResetRestoresDefaults) {
    auto& registry = layer_->registry();
    auto& workspace = registry.workspace();
    const editor::EditorContext context(layer_->session());
    registry.execute("view.inspector", context);
    frame();
    EXPECT_FALSE(ImGui::FindWindowByName("###window.inspector")->Active);
    const std::string saved = ImGui::SaveIniSettingsToMemory();
    EXPECT_EQ(saved.find("[VulcalWorkspace][Windows]"), std::string::npos);
    EXPECT_EQ(saved.find("inspector=0"), std::string::npos);
    EXPECT_NE(saved.find("[Docking][Data]"), std::string::npos);
    workspace.set_open("inspector", true);
    ImGui::LoadIniSettingsFromMemory(saved.c_str());
    EXPECT_TRUE(registry.checked("view.inspector", context));
    workspace.set_open("inspector", false);
    frame();
    EXPECT_FALSE(ImGui::FindWindowByName("###window.inspector")->Active);
    ImGui::ActivateItemByID(ImGui::FindWindowByName("##EditorToolbar")->GetID("###view.reset_layout"));
    frame();
    frame();
    EXPECT_TRUE(registry.checked("view.inspector", context));
    const auto* inspector = ImGui::FindWindowByName("###window.inspector");
    EXPECT_TRUE(inspector->Active);
    EXPECT_NE(inspector->DockId, 0u);
    EXPECT_GT(inspector->Pos.x, ImGui::FindWindowByName("###window.viewport")->Pos.x);
}

TEST_F(EditorLayerTest, ViewMenuStateAndGizmoKeysFollowRegisteredOperators) {
    using namespace editor;
    ScriptProject project;
    create_project(project.directory, "Workspace");
    const EditorContext ctx(layer_->session());
    auto& registry = layer_->registry();
    EXPECT_TRUE(registry.checked("view.inspector", ctx));
    registry.execute("view.inspector", ctx);
    EXPECT_FALSE(registry.checked("view.inspector", ctx));
    registry.execute("view.reset_layout", ctx);
    EXPECT_TRUE(registry.checked("view.inspector", ctx));
    frame();
    ImGui::GetIO().AddKeyEvent(ImGuiKey_E, true);
    frame();
    ImGui::GetIO().AddKeyEvent(ImGuiKey_E, false);
    frame();
    EXPECT_TRUE(registry.checked("viewport.rotate", ctx));
    EXPECT_FALSE(registry.checked("viewport.translate", ctx));
}

TEST_F(EditorLayerTest, FloatingGizmoButtonsUseRegisteredOperatorsBeforeAProjectIsOpened) {
    auto& registry = layer_->registry();
    const auto ctx = registry.context();
    const auto* window = ImGui::FindWindowByName("###window.viewport");
    ASSERT_NE(window, nullptr);
    const auto origin = window->DC.CursorStartPos;
    click({ origin.x + 94, origin.y + 31 });
    EXPECT_TRUE(registry.checked("viewport.rotate", ctx));
    EXPECT_FALSE(registry.checked("viewport.translate", ctx));
    EXPECT_TRUE(registry.checked("viewport.toggle_space", ctx));
    click({ origin.x + 162, origin.y + 31 });
    EXPECT_FALSE(registry.checked("viewport.toggle_space", ctx));
    EXPECT_FALSE(layer_->session().selected_entity());
}

struct FrameProbe {
    static constexpr auto id = "test.frames";
    std::vector<int>& phases_;
    bool& fail_;
    void register_editor(editor::PluginRegistration& r) {
        r.frame_hooks({
            .begin_ = [this](const auto&) { phases_.push_back(1); },
            .input_ = [this](const auto&, float seconds, SDL_Window* window) {
                EXPECT_GT(seconds, 0);
                EXPECT_NE(window, nullptr);
                phases_.push_back(2);
                return false;
            },
            .render_ = [this](const editor::EditorContext& ctx, editor::EditorRenderFrame& frame) {
                phases_.push_back(3);
                EXPECT_EQ(frame.sampled_.size(), ctx.operators().has_plugin("vulcal.viewport") ? 1u : 0u);
                if (fail_) throw std::runtime_error("incomplete graph");
            },
            .after_render_ = [this](const auto&, auto&) { phases_.push_back(4); },
        });
    }
};

TEST_F(EditorLayerTest, RenderHooksAbortFailedGraphsAndUnloadIndependentlyOfTheViewport) {
    auto& registry = layer_->registry();
    std::vector<int> phases;
    bool fail = true;
    registry.add_plugin<FrameProbe>(phases, fail);
    EXPECT_THROW(frame(), std::runtime_error);
    EXPECT_EQ(phases, (std::vector<int>{ 1, 2, 3 }));
    phases.clear();
    fail = false;
    frame();
    EXPECT_EQ(phases, (std::vector<int>{ 1, 2, 3, 4 }));
    phases.clear();
    ASSERT_TRUE(registry.remove_plugin("vulcal.viewport"));
    frame();
    EXPECT_EQ(phases, (std::vector<int>{ 1, 2, 3, 4 }));
    EXPECT_FALSE(registry.find("viewport.translate"));
    EXPECT_TRUE(registry.find("view.reset_layout"));
    phases.clear();
    ASSERT_TRUE(registry.remove_plugin(FrameProbe::id));
    frame();
    EXPECT_TRUE(phases.empty());
}

} // namespace
