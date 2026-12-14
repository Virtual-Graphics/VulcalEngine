#include "vulcal_editor/core/editor_registry.h"
#include "vulcal_editor/plugins/workspace_plugin.h"
#include "vulcal_editor/settings/settings_storage.h"
#include "vulcal_editor/workspace/workspace_storage.h"
#include "base/uuid.h"

#include <chrono>
#include <gtest/gtest.h>

namespace {
using namespace editor;

struct WorkspaceFiles : testing::Test {
    const std::filesystem::path root = std::filesystem::temp_directory_path() / ("ve-workspace-" + base::UUID::generate().to_string());
    WorkspaceStorage files{ root };
    void TearDown() override { std::filesystem::remove_all(root); }
};

TEST(WorkspaceAutoSave, DebouncesEditsBoundsWaitAndBacksOffAfterFailure) {
    settings::AutoSave save;
    EXPECT_FALSE(save.due(60));
    save.mark_dirty();
    EXPECT_FALSE(save.due(1));
    save.mark_dirty();
    EXPECT_FALSE(save.due(1));
    EXPECT_TRUE(save.due(1));
    save.failed();
    EXPECT_TRUE(save.dirty());
    EXPECT_FALSE(save.due(9));
    EXPECT_TRUE(save.due(1));
    save.saved();
    for (int i = 0; i < 30; ++i) {
        save.mark_dirty();
        EXPECT_EQ(save.due(1), i == 29);
    }
}

TEST_F(WorkspaceFiles, UserSaveDelayAndDisableOnlyAffectTimedWorkspaceWrites) {
    EditorSession session;
    EditorRegistry registry(session);
    registry.add_plugin<WorkspacePlugin>();
    auto& prefs = registry.preferences();
    prefs.initialize(root);
    auto& ws = registry.workspace();
    ws.initialize(root);
    prefs.set(WorkspacePreferences{ false, 4 });
    ws.update(40);
    ASSERT_TRUE(ws.dirty());
    EXPECT_FALSE(files.exists());
    prefs.update(2);
    EXPECT_FALSE(prefs.dirty());
    EXPECT_TRUE(std::filesystem::exists(root / "preferences.yaml"));
    ws.request({ WorkspaceAction::Save });
    ws.update(0);
    EXPECT_TRUE(files.exists());
    EXPECT_FALSE(ws.dirty());
    prefs.set(WorkspacePreferences{ true, 4 });
    EXPECT_THROW(prefs.set(WorkspacePreferences{ true, 0 }), std::invalid_argument);
    ws.mark_dirty();
    ws.update(3);
    EXPECT_TRUE(ws.dirty());
    ws.update(1);
    EXPECT_FALSE(ws.dirty());
    EXPECT_TRUE(prefs.dirty());
    ws.request({ WorkspaceAction::Reset });
    ws.update(0);
    EXPECT_EQ(prefs.get<WorkspacePreferences>().delay_, 4);
}

TEST_F(WorkspaceFiles, RoundTripsOrderVisibilityLayoutAndUnknownPlugins) {
    WorkspaceCatalog catalog;
    catalog.entries_.push_back({ "42", "Debug" });
    catalog.projects_["project.vproj"] = catalog.active_ = "42";
    files.save_catalog(catalog);
    auto restored = files.catalog();
    EXPECT_EQ(restored.entries_.at(1).name_, "Debug");
    EXPECT_EQ(restored.active_, "42");
    EXPECT_EQ(restored.projects_.at("project.vproj"), "42");
    WorkspaceSnapshot snapshot;
    snapshot.layout_ = "[Window][window.viewport]\nSize=100,1024\n";
    snapshot.visibility_["inspector"] = false;
    snapshot.plugins_["missing"]["data"]["x"] = 5;
    files.save("42", snapshot);
    auto data = files.load("42");
    EXPECT_EQ(data.layout_, snapshot.layout_);
    EXPECT_FALSE(data.visibility_.at("inspector"));
    EXPECT_EQ(data.plugins_.at("missing")["data"]["x"].as<int>(), 5);
    files.save("42", {});
    EXPECT_TRUE(files.load("42").plugins_.empty());
}

TEST_F(WorkspaceFiles, RejectsInvalidPathsAndDamagedLayoutsAndCleansUpFailedWrites) {
    EXPECT_THROW(files.save("../invalid", {}), std::runtime_error);
    files.save("layout", {});
    const auto path = root / "workspaces/layout.yaml";
    auto doc = YAML::Load(settings::read(path));
    doc["layout"]["data"] = "incomplete";
    settings::write_atomic(path, YAML::Dump(doc));
    EXPECT_THROW(files.load("layout"), std::runtime_error);
    EXPECT_THROW(settings::write_atomic(root / "workspaces", "bad"), std::runtime_error);
    EXPECT_TRUE(std::filesystem::exists(path));
    EXPECT_EQ(std::distance(std::filesystem::directory_iterator(root), {}), 1);
}

struct BrushPlugin {
    static constexpr auto id = "tools.brush";
    struct State { int size_ = 5; std::string mode_ = "Normal"; } state_;
    void register_editor(PluginRegistration& r) {
        r.types().type<State>("brush.state").property("size", &State::size_).property("mode", &State::mode_);
        r.workspace_state(state_);
        r.window({ "brush", "Brush" });
    }
};

TEST_F(WorkspaceFiles, WorkspaceOperatorsValidateTargetsBeforeQueuingAndRespectPluginLifetime) {
    using enum OperatorResult;
    EditorSession session;
    session.document().new_scene();
    EditorRegistry registry(session);
    auto& ws = registry.workspace();
    ws.initialize(root);
    registry.add_plugin<WorkspacePlugin>();
    const auto ctx = registry.context();
    EXPECT_FALSE(registry.poll("workspace.switch", ctx));
    EXPECT_FALSE(registry.poll("workspace.delete", ctx));
    EXPECT_EQ(registry.execute("workspace.new", ctx, WorkspaceParams{ {}, "Layout" }), Disabled);
    EXPECT_EQ(registry.execute("workspace.new", ctx, WorkspaceParams{ {}, "Debug" }), Finished);
    EXPECT_EQ(ws.active().name_, "Layout");
    EXPECT_EQ(registry.execute("workspace.save", ctx), Disabled);
    ws.update(0);
    const auto debug = ws.active().id_;
    EXPECT_EQ(ws.active().name_, "Debug");
    EXPECT_EQ(registry.execute("workspace.delete", ctx, WorkspaceParams{ "layout" }), Disabled);
    EXPECT_EQ(registry.execute("workspace.rename", ctx, WorkspaceParams{ debug, "Layout" }), Disabled);
    EXPECT_EQ(registry.execute("workspace.switch", ctx, WorkspaceParams{ "missing" }), Disabled);
    EXPECT_EQ(registry.invoke("workspace.rename", ctx, WorkspaceParams{ "layout", "Modeling" }), Pending);
    EXPECT_EQ(registry.confirm_operator(), Finished);
    ws.update(0);
    EXPECT_EQ(ws.active().id_, debug);
    EXPECT_EQ(ws.catalog().find("layout")->name_, "Modeling");
    EXPECT_EQ(registry.invoke("workspace.delete", ctx), Pending);
    registry.cancel_operator();
    EXPECT_FALSE(ws.busy());
    EXPECT_EQ(registry.invoke("workspace.reset", ctx), Pending);
    ASSERT_TRUE(registry.remove_plugin(WorkspacePlugin::id));
    EXPECT_TRUE(registry.pending_operator().empty());
    EXPECT_FALSE(registry.find("workspace.reset"));
    EXPECT_TRUE(registry.menus().empty());
    EXPECT_FALSE(session.document().scene_dirty());
    EXPECT_FALSE(session.document().can_undo());
}

TEST_F(WorkspaceFiles, QueuedChangesWaitForSceneGesturesAndDraftsToEnd) {
    EditorSession session;
    session.document().new_scene();
    EditorRegistry registry(session);
    auto& ws = registry.workspace();
    registry.add_plugin<WorkspacePlugin>();
    auto gesture = session.document().begin_interaction("Move");
    ASSERT_EQ(registry.invoke("workspace.duplicate", registry.context()), OperatorResult::Pending);
    ws.request({ WorkspaceAction::New, {}, "Studio" });
    ws.update(0);
    EXPECT_TRUE(ws.busy());
    EXPECT_EQ(registry.pending_operator(), "workspace.duplicate");
    registry.cancel_operator();
    ws.update(0);
    EXPECT_TRUE(ws.busy());
    EXPECT_TRUE(gesture.active());
    gesture.cancel();
    ws.update(0);
    EXPECT_FALSE(ws.busy());
    EXPECT_EQ(ws.active().name_, "Studio");
}

TEST_F(WorkspaceFiles, WindowChangesOnlyWriteTheActiveSnapshot) {
    EditorSession session;
    EditorRegistry registry(session);
    registry.add_plugin<BrushPlugin>();
    auto& ws = registry.workspace();
    ws.initialize(root);
    ws.flush();
    const auto catalog = root / "session.yaml";
    std::filesystem::last_write_time(catalog, std::filesystem::last_write_time(catalog) - std::chrono::hours(1));
    const auto before = std::filesystem::last_write_time(catalog);
    ws.set_open("brush", true);
    EXPECT_FALSE(ws.dirty());
    ws.set_open("brush", false);
    ws.update(2);
    EXPECT_FALSE(ws.dirty());
    EXPECT_FALSE(files.load("layout").visibility_.at("brush"));
    EXPECT_EQ(std::filesystem::last_write_time(catalog), before);
}

TEST_F(WorkspaceFiles, BrokenStartupFilesAreNotOverwrittenByInMemoryRecovery) {
    files.save_catalog({});
    const auto layout = root / "workspaces/layout.yaml";
    settings::write_atomic(layout, "version: 999");
    const auto original = settings::read(root / "session.yaml");
    EditorSession session;
    EditorRegistry registry(session);
    auto& ws = registry.workspace();
    EXPECT_THROW(ws.initialize(root), std::exception);
    ws.request({ WorkspaceAction::New, {}, "Temporary" });
    ws.update(0);
    ws.flush();
    EXPECT_EQ(ws.active().name_, "Temporary");
    EXPECT_EQ(settings::read(root / "session.yaml"), original);
    EXPECT_EQ(settings::read(layout), "version: 999");
}

TEST_F(WorkspaceFiles, AutoSaveReportsOneErrorUntilAWriteSucceeds) {
    EditorSession session;
    EditorRegistry registry(session);
    auto& ws = registry.workspace();
    ws.initialize(root);
    settings::write_atomic(root / "workspaces", "not a directory");
    ws.update(2);
    EXPECT_TRUE(registry.interaction().take_error());
    ws.update(10);
    EXPECT_FALSE(registry.interaction().take_error());
    EXPECT_TRUE(ws.dirty());
    std::filesystem::remove(root / "workspaces");
    ws.update(9);
    EXPECT_FALSE(files.exists());
    ws.update(1);
    EXPECT_TRUE(files.exists());
    EXPECT_FALSE(ws.dirty());
}

TEST_F(WorkspaceFiles, PluginValuesSurviveUnloadSwitchAndRestartWithoutSceneHistory) {
    using enum WorkspaceAction;
    std::string copy;
    {
        EditorSession session;
        session.document().new_scene();
        const auto entity = session.document().create_entity();
        EditorRegistry registry(session);
        auto& workspace = registry.workspace();
        workspace.initialize(root);
        auto& brush = registry.add_plugin<BrushPlugin>();
        brush.state_.size_ = 42;
        workspace.set_open("brush", false);
        workspace.request({ Duplicate, {}, "Debug" });
        workspace.update(0);
        copy = workspace.active().id_;
        EXPECT_EQ(workspace.active().name_, "Debug");
        EXPECT_FALSE(workspace.is_open("brush"));
        EXPECT_EQ(brush.state_.size_, 42);
        brush.state_.size_ = 100;
        workspace.reset_layout();
        EXPECT_EQ(brush.state_.size_, 100);
        EXPECT_TRUE(workspace.is_open("brush"));
        ASSERT_TRUE(registry.remove_plugin(BrushPlugin::id));
        workspace.request({ Switch, "layout" });
        workspace.update(0);
        EXPECT_FALSE(workspace.is_open("brush"));
        auto& restored = registry.add_plugin<BrushPlugin>();
        EXPECT_EQ(restored.state_.size_, 42);
        EXPECT_FALSE(workspace.is_open("brush"));
        workspace.request({ Switch, copy });
        workspace.update(0);
        EXPECT_EQ(restored.state_.size_, 100);
        EXPECT_TRUE(workspace.is_open("brush"));
        EXPECT_EQ(session.selected_entity(), entity);
        ASSERT_TRUE(session.document().undo());
        EXPECT_FALSE(session.document().can_undo());
        EXPECT_FALSE(session.document().scene_dirty());
        workspace.flush();
    }
    EditorSession session;
    EditorRegistry registry(session);
    auto& brush = registry.add_plugin<BrushPlugin>();
    auto& workspace = registry.workspace();
    workspace.initialize(root);
    EXPECT_EQ(workspace.active().id_, copy);
    EXPECT_EQ(brush.state_.size_, 100);
    workspace.request({ Rename, copy, "My Tools" });
    workspace.update(0);
    EXPECT_EQ(files.catalog().find(copy)->name_, "My Tools");
    workspace.request({ Reset, copy });
    workspace.update(0);
    EXPECT_EQ(brush.state_.size_, 5);
    workspace.request({ Delete, copy });
    workspace.update(0);
    EXPECT_EQ(workspace.active().id_, "layout");
    EXPECT_EQ(brush.state_.size_, 42);
    EXPECT_FALSE(std::filesystem::exists(root / "workspaces" / (copy + ".yaml")));
    EXPECT_THROW(workspace.request({ Delete, "layout" }), std::invalid_argument);
    EXPECT_THROW(workspace.request({ New, {}, "Layout" }), std::invalid_argument);
}

TEST_F(WorkspaceFiles, MigratesLegacyIniOnceAndSeparatesBackendLayoutFromVisibility) {
    auto legacy = root / "vulcal_editor.ini";
    const std::string ini = "[Window][window.brush]\r\nSize=42,50\r\n[VulcalWorkspace][Windows]\r\nbrush=0\r\n";
    settings::write_atomic(legacy, ini);
    EditorSession session;
    EditorRegistry registry(session);
    auto& workspace = registry.workspace();
    workspace.initialize(root, legacy);
    registry.add_plugin<BrushPlugin>();
    EXPECT_FALSE(workspace.is_open("brush"));
    workspace.set_open("brush", true);
    workspace.update(1);
    EXPECT_FALSE(files.exists());
    workspace.update(1);
    EXPECT_FALSE(workspace.dirty());
    EXPECT_EQ(settings::read(legacy), ini);
    EXPECT_EQ(files.load("layout").layout_, "[Window][window.brush]\nSize=42,50\n");
    EditorRegistry restarted(session);
    restarted.workspace().initialize(root, legacy);
    restarted.add_plugin<BrushPlugin>();
    EXPECT_TRUE(restarted.workspace().is_open("brush"));
}

TEST_F(WorkspaceFiles, FailedReadOrWriteNeverReplacesTheCurrentWorkspace) {
    EditorSession session;
    EditorRegistry registry(session);
    auto& workspace = registry.workspace();
    workspace.initialize(root);
    auto& brush = registry.add_plugin<BrushPlugin>();
    workspace.request({ WorkspaceAction::New, {}, "Fresh" });
    workspace.update(0);
    brush.state_.size_ = 17;
    const auto other = workspace.active().id_;
    settings::write_atomic(root / "workspaces/layout.yaml", "invalid");
    workspace.request({ WorkspaceAction::Switch, "layout" });
    EXPECT_THROW(workspace.update(0), std::exception);
    EXPECT_EQ(workspace.active().id_, other);
    EXPECT_EQ(brush.state_.size_, 17);
    files.save("layout", {});
    const auto path = root / "workspaces" / (other + ".yaml");
    std::filesystem::remove(path);
    std::filesystem::create_directory(path);
    workspace.request({ WorkspaceAction::Switch, "layout" });
    EXPECT_THROW(workspace.update(0), std::runtime_error);
    EXPECT_EQ(workspace.active().id_, other);
    EXPECT_TRUE(workspace.dirty());
    EXPECT_EQ(brush.state_.size_, 17);
    std::filesystem::remove(path);
    workspace.update(10);
    EXPECT_FALSE(workspace.dirty());
    EXPECT_EQ(files.load(other).plugins_.at(BrushPlugin::id)["data"]["size"].as<int>(), 17);
}

TEST_F(WorkspaceFiles, IncompletePluginStateFallsBackAsAWholeAndUnloadedStateIsRetained) {
    WorkspaceSnapshot data;
    data.plugins_[BrushPlugin::id] = YAML::Load("{version: 1, data: {size: 99}}");
    data.plugins_["missing"] = YAML::Load("{version: 3, data: {field: active}}");
    files.save_catalog({});
    files.save("layout", data);
    EditorSession session;
    EditorRegistry registry(session);
    registry.workspace().initialize(root);
    auto& brush = registry.add_plugin<BrushPlugin>();
    EXPECT_EQ(brush.state_.size_, 5);
    EXPECT_TRUE(registry.interaction().take_error());
    registry.workspace().flush();
    EXPECT_EQ(files.load("layout").plugins_.at("missing")["data"]["field"].as<std::string>(), "active");
}

} // namespace
