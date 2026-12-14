#include "base/uuid.h"
#include "vulcal_editor/plugins/console_plugin.h"
#include "vulcal_editor/core/editor_registry.h"
#include "vulcal_editor/plugins/command_search.h"

#include <gtest/gtest.h>
#include <spdlog/logger.h>
#include <spdlog/sinks/ostream_sink.h>
#include <sstream>

namespace {
using namespace editor;

struct ConsoleCapture : testing::Test {
    std::shared_ptr<ConsoleLog> log = std::make_shared<ConsoleLog>();
    spdlog::logger source{ "test", log };
    ConsoleState state;
    void SetUp() override { source.set_level(spdlog::level::trace); }
};

TEST_F(ConsoleCapture, FiltersChannelsAndMultilineTextWithoutChangingTheLogger) {
    source.trace("tracing");
    source.debug("debugging");
    source.info("Loading textures");
    source.warn("[render] Missing Texture");
    source.error("[script] failed\n  near texture.lua:12");
    source.critical("critical");
    ASSERT_EQ(log->visible(state).size(), 4);
    EXPECT_EQ(log->count(ConsoleGroup::Debug), 2);
    EXPECT_EQ(log->count(ConsoleGroup::Error), 2);
    EXPECT_EQ(log->visible(state).front()->time_.size(), 12);
    state.search_ = "TEXTURE";
    state.warnings_ = false;
    state.timestamps_ = false;
    EXPECT_EQ(log->copy_text(state), "[info] Loading textures\n[error] [script] failed\n  near texture.lua:12");
    source.info("Another Texture");
    ASSERT_EQ(log->visible(state).size(), 3);
    state = {};
    state.debug_ = true;
    EXPECT_EQ(log->visible(state).size(), 7);
    EXPECT_EQ(source.level(), spdlog::level::trace);
}

TEST_F(ConsoleCapture, ReducingCapacityImmediatelyTrimsFilteredPointersAndCounts) {
    source.info("visible");
    source.debug("hidden");
    source.error("keep");
    source.warn("also keep");
    ASSERT_EQ(log->visible(state).size(), 3);
    log->set_capacity(2);
    EXPECT_EQ(log->count(ConsoleGroup::Debug), 0);
    EXPECT_EQ(log->count(ConsoleGroup::Info), 0);
    ASSERT_EQ(log->visible(state).size(), 2);
    EXPECT_EQ(log->visible(state).front()->message_, "keep");
    source.debug("new hidden");
    EXPECT_EQ(log->visible(state).size(), 1);
    log->set_capacity(5);
    state.debug_ = true;
    EXPECT_EQ(log->visible(state).size(), 2);
    EXPECT_THROW(log->set_capacity(0), std::invalid_argument);
}

TEST_F(ConsoleCapture, EvictsVisibleAndHiddenEntriesAndResetsCountersOnClear) {
    source.info("old");
    source.debug("hidden");
    for (std::size_t i = 0; i < ConsoleLog::capacity; ++i) source.warn("message {}", i);
    ASSERT_EQ(log->visible(state).size(), ConsoleLog::capacity);
    EXPECT_EQ(log->visible(state).front()->message_, "message 0");
    EXPECT_EQ(log->count(ConsoleGroup::Warning), ConsoleLog::capacity);
    EXPECT_EQ(log->count(ConsoleGroup::Debug), 0);
    EXPECT_EQ(log->count(ConsoleGroup::Info), 0);
    const auto last = log->visible(state).back()->id_;
    log->clear();
    EXPECT_TRUE(log->empty());
    EXPECT_TRUE(log->visible(state).empty());
    EXPECT_EQ(log->count(ConsoleGroup::Warning), 0);
    source.info("fresh");
    EXPECT_GT(log->visible(state).front()->id_, last);
}

TEST_F(ConsoleCapture, OwnsBoundedMessagesWithoutSplittingUtf8OrTruncatingAtNul) {
    std::string prefix(ConsoleLog::message_limit - 4, 'x');
    source.info("{}", prefix + "测试");
    source.info("{}", std::string("abc\0def", 7));
    ASSERT_EQ(log->visible(state).size(), 2);
    EXPECT_EQ(log->visible(state).front()->message_, prefix + "...");
    EXPECT_EQ(log->visible(state).back()->message_, "abc def");
}

TEST(ConsolePluginTest, SubscribesOnceAndUnloadsWithoutChangingOtherSinksOrSceneHistory) {
    std::ostringstream terminal;
    auto original = std::make_shared<spdlog::sinks::ostream_sink_st>(terminal);
    auto logger = std::make_shared<spdlog::logger>("test", original);
    EditorSession session;
    session.document().new_scene();
    EditorRegistry registry(session);
    const auto ctx = registry.context();
    registry.add_plugin<ConsolePlugin>(logger);
    ASSERT_EQ(logger->sinks().size(), 2);
    EXPECT_FALSE(registry.checked("view.console", ctx));
    EXPECT_FALSE(registry.poll("console.clear", ctx));
    EXPECT_FALSE(registry.poll("console.copy", ctx)); // No platform clipboard without ImGui.
    EXPECT_EQ(registry.shortcut("view.console"), ImGuiMod_Ctrl | ImGuiKey_GraveAccent);
    logger->warn("a message while hidden");
    EXPECT_TRUE(registry.poll("console.clear", ctx));
    auto matches = command_search::search(ctx, "clear console");
    ASSERT_FALSE(matches.empty());
    EXPECT_EQ(matches.front().op_->id_, "console.clear");
    EXPECT_EQ(registry.execute("console.clear", ctx), OperatorResult::Finished);
    EXPECT_FALSE(registry.poll("console.clear", ctx));
    EXPECT_FALSE(session.document().can_undo());
    EXPECT_FALSE(session.document().scene_dirty());
    ASSERT_TRUE(registry.remove_plugin(ConsolePlugin::id));
    ASSERT_EQ(logger->sinks().size(), 1);
    EXPECT_EQ(logger->sinks().front(), original);
    logger->info("still logging");
    EXPECT_NE(terminal.str().find("a message while hidden"), std::string::npos);
    EXPECT_NE(terminal.str().find("still logging"), std::string::npos);
    EXPECT_FALSE(registry.find("view.console"));
    EXPECT_FALSE(registry.find("console.clear"));
    EXPECT_TRUE(registry.toolbar().empty());
    registry.add_plugin<ConsolePlugin>(logger);
    EXPECT_FALSE(registry.poll("console.clear", ctx));
    registry.clear();
    EXPECT_EQ(logger->sinks().size(), 1);
}

struct Conflict {
    static constexpr auto id = "test.console_conflict";
    void register_editor(PluginRegistration& r) { r.window({ "console", "Other Console" }); }
};

TEST(ConsolePluginTest, FailedRegistrationReleasesItsSubscription) {
    auto logger = std::make_shared<spdlog::logger>("test");
    EditorSession session;
    EditorRegistry registry(session);
    registry.add_plugin<Conflict>();
    EXPECT_THROW(registry.add_plugin<ConsolePlugin>(logger), std::invalid_argument);
    EXPECT_TRUE(logger->sinks().empty());
    EXPECT_FALSE(registry.find("console.clear"));
}

TEST(ConsolePluginTest, WorkspaceSettingsSurviveReloadButMessagesAreSessionOnly) {
    const auto root = std::filesystem::temp_directory_path() / ("ve-console-" + base::UUID::generate().to_string());
    auto logger = std::make_shared<spdlog::logger>("test");
    EditorSession session;
    {
        EditorRegistry registry(session);
        registry.add_plugin<ConsolePlugin>(logger);
        auto& workspace = registry.workspace();
        workspace.initialize(root);
        const auto ctx = registry.context();
        workspace.request({ WorkspaceAction::Duplicate, {}, "Debug" });
        workspace.update(0);
        registry.execute("view.console", ctx);
        registry.execute("console.timestamps", ctx);
        registry.execute("console.auto_scroll", ctx);
        logger->warn("only-in-this-session");
        const auto debug = workspace.active().id_;
        workspace.request({ WorkspaceAction::Switch, "layout" });
        workspace.update(0);
        EXPECT_FALSE(workspace.is_open("console"));
        EXPECT_TRUE(registry.checked("console.timestamps", ctx));
        EXPECT_TRUE(registry.checked("console.auto_scroll", ctx));
        EXPECT_TRUE(registry.poll("console.clear", ctx));
        workspace.request({ WorkspaceAction::Switch, debug });
        workspace.update(0);
        EXPECT_TRUE(workspace.is_open("console"));
        EXPECT_FALSE(registry.checked("console.timestamps", ctx));
        EXPECT_FALSE(registry.checked("console.auto_scroll", ctx));
        EXPECT_TRUE(registry.poll("console.clear", ctx));
        const auto saved = settings::read(root / "workspaces" / (debug + ".yaml"));
        EXPECT_EQ(saved.find("only-in-this-session"), std::string::npos);
    }
    EXPECT_TRUE(logger->sinks().empty());
    EditorRegistry restarted(session);
    restarted.workspace().initialize(root);
    restarted.add_plugin<ConsolePlugin>(logger);
    EXPECT_TRUE(restarted.workspace().is_open("console"));
    EXPECT_FALSE(restarted.checked("console.timestamps", restarted.context()));
    EXPECT_FALSE(restarted.poll("console.clear", restarted.context()));
    std::filesystem::remove_all(root);
}

} // namespace
