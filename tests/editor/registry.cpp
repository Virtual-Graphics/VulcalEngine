#include "vulcal_editor/core/editor_context.h"
#include "vulcal_editor/core/editor_registry.h"

#include <gtest/gtest.h>

namespace {
using namespace editor;

struct TestPlugin {
    static constexpr auto id = "test";
    explicit TestPlugin(std::vector<int>& events) : events_(events) {}
    ~TestPlugin() { events_.push_back(-1); }
    void register_editor(PluginRegistration& registration) {
        registration.add_operator({ "test.run", "Run",
            [](const EditorContext& ctx) { return ctx.session().has_scene(); },
            [this](const EditorContext&) { events_.push_back(1); return OperatorResult::Finished; } });
        registration.menu("Test", "test.run");
        registration.bind(ImGuiMod_Ctrl | ImGuiKey_T, "test.run");
    }
    std::vector<int>& events_;
};

struct Extension {
    static constexpr auto id = "extension";
    explicit Extension(std::vector<int>& events) : events_(events) {}
    ~Extension() { events_.push_back(-2); }
    void register_editor(PluginRegistration& registration) { registration.popup("rows", "test.run"); }
    std::vector<int>& events_;
};

TEST(EditorRegistry, ChecksPollAtInvocationAndReleasesOwnedContributions) {
    std::vector<int> events;
    EditorSession session;
    EditorContext ctx(session);
    EditorRegistry registry(session);
    registry.add_plugin<TestPlugin>(events);
    EXPECT_THROW(registry.add_plugin<TestPlugin>(events), std::invalid_argument);
    EXPECT_FALSE(registry.poll("test.run", ctx));
    EXPECT_EQ(registry.execute("test.run", ctx), OperatorResult::Disabled);
    EXPECT_TRUE(events.empty());
    session.document().new_scene();
    EXPECT_TRUE(registry.poll("test.run", ctx));
    EditorSession other;
    other.document().new_scene();
    EXPECT_FALSE(registry.poll("test.run", EditorContext(other)));
    EXPECT_EQ(registry.execute("test.run", EditorContext(other)), OperatorResult::Disabled);
    EXPECT_EQ(registry.execute("test.run", ctx), OperatorResult::Finished);
    EXPECT_EQ(registry.shortcut("test.run"), ImGuiMod_Ctrl | ImGuiKey_T);
    EXPECT_TRUE(registry.remove_plugin("test"));
    EXPECT_FALSE(registry.remove_plugin("test"));
    EXPECT_EQ(events, (std::vector<int>{ 1, -1 }));
    EXPECT_TRUE(registry.menus().empty());
    EXPECT_TRUE(registry.keymap().empty());
    EXPECT_FALSE(registry.poll("test.run", ctx));
    EXPECT_THROW(registry.execute("test.run", ctx), std::invalid_argument);
}

TEST(EditorRegistry, ProtectsDependentBindingsAndTearsDownInReverseOrder) {
    std::vector<int> events;
    {
        EditorSession session;
        EditorRegistry registry(session);
        registry.add_plugin<TestPlugin>(events);
        registry.add_plugin<Extension>(events);
        EXPECT_THROW(registry.remove_plugin("test"), std::invalid_argument);
        EXPECT_TRUE(events.empty());
        ASSERT_EQ(registry.menus().size(), 2u);
        EXPECT_TRUE(registry.menus()[1].popup_);
    }
    EXPECT_EQ(events, (std::vector<int>{ -2, -1 }));
}

struct BadPlugin {
    static constexpr auto id = "bad";
    enum Failure { Throw, Duplicate, KeyConflict, Unknown } failure_;
    void register_editor(PluginRegistration& r) {
        const auto execute = [](const EditorContext&) { return OperatorResult::Finished; };
        r.add_operator({ "bad.partial", "Partial", {}, execute });
        r.menu("Test", "bad.partial");
        switch (failure_) {
            case Throw: throw std::runtime_error("Registration interrupted");
            case Duplicate: r.add_operator({ "test.run", "Duplicate", {}, execute }); break;
            case KeyConflict: r.bind(ImGuiMod_Ctrl | ImGuiKey_T, "bad.partial"); break;
            case Unknown: r.popup("rows", "missing"); break;
        }
    }
};

TEST(EditorRegistry, OnlySuccessfulOwnerRemovalResolvesTheActiveTool) {
    std::vector<int> events;
    EditorSession session;
    EditorRegistry registry(session);
    registry.add_plugin<TestPlugin>(events);
    registry.add_plugin<Extension>(events);
    auto& doc = session.document();
    doc.set_scene(std::make_unique<vulcal::scene::Scene>());
    const auto entity = session.scene().create_entity();
    using vulcal::scene::TagComponent;
    auto tool = doc.begin_interaction("Preview", TestPlugin::id);
    tool.set_component(entity, TagComponent{ "Temporary" });
    EXPECT_THROW(registry.remove_plugin(TestPlugin::id), std::invalid_argument);
    ASSERT_TRUE(tool.active());
    ASSERT_TRUE(registry.remove_plugin(Extension::id));
    EXPECT_TRUE(tool.active());
    EXPECT_EQ(entity.get_component<TagComponent>().name_, "Temporary");
    ASSERT_TRUE(registry.remove_plugin(TestPlugin::id));
    EXPECT_FALSE(tool.active());
    EXPECT_EQ(entity.get_component<TagComponent>(), TagComponent{});
    EXPECT_FALSE(doc.scene_dirty());
    registry.add_plugin<TestPlugin>(events);
    tool = doc.begin_interaction("Keep", TestPlugin::id, EditDecision::Commit);
    tool.set_component(entity, TagComponent{ "Committed" });
    registry.clear();
    EXPECT_FALSE(tool.active());
    EXPECT_EQ(doc.undo_label(), "Keep");
    ASSERT_TRUE(doc.undo());
    EXPECT_EQ(entity.get_component<TagComponent>(), TagComponent{});
}

TEST(EditorRegistry, FailedToolCancellationDoesNotPublishAPartialUninstall) {
    struct Counter { int value_; };
    struct Policy {
        static int capture(const Counter& value) { return value.value_; }
        static Counter restore(int state) {
            if (state < 0) throw std::runtime_error("Invalid counter");
            return Counter{ state };
        }
    };
    std::vector<int> events;
    EditorSession session;
    EditorRegistry registry(session);
    registry.add_plugin<TestPlugin>(events);
    session.schema().component<Counter, Policy>("test.counter", "counter");
    auto& doc = session.document();
    doc.new_scene();
    const auto entity = session.scene().create_entity();
    entity.add_component<Counter>(Counter{ -1 });
    auto tool = doc.begin_interaction("Preview", TestPlugin::id);
    tool.set_component(entity, Counter{ 1 });
    EXPECT_THROW(registry.remove_plugin(TestPlugin::id), std::runtime_error);
    EXPECT_TRUE(registry.has_plugin(TestPlugin::id));
    EXPECT_NE(registry.find("test.run"), nullptr);
    EXPECT_TRUE(events.empty());
    EXPECT_TRUE(doc.history_faulted());
    EXPECT_TRUE(doc.scene_dirty());
    EXPECT_FALSE(tool.active());
    EXPECT_TRUE(registry.remove_plugin(TestPlugin::id));
}

TEST(EditorRegistry, FailedRegistrationDoesNotPublishPartialContributions) {
    std::vector<int> events;
    EditorSession session;
    EditorRegistry registry(session);
    registry.add_plugin<TestPlugin>(events);
    EXPECT_THROW(registry.add_plugin<BadPlugin>(BadPlugin::Throw), std::runtime_error);
    for (const auto failure: { BadPlugin::Duplicate, BadPlugin::KeyConflict, BadPlugin::Unknown }) {
        EXPECT_THROW(registry.add_plugin<BadPlugin>(failure), std::invalid_argument);
        EXPECT_FALSE(registry.has_plugin("bad"));
        EXPECT_EQ(registry.find("bad.partial"), nullptr);
        EXPECT_EQ(registry.menus().size(), 1u);
        EXPECT_EQ(registry.keymap().size(), 1u);
    }
}

TEST(EditorContext, DeletedAndForeignTargetsNeverFallBackToSelection) {
    EditorSession session;
    session.document().new_scene();
    auto target = session.document().create_entity();
    auto selected = session.document().create_entity();
    EditorContext row(session, target);
    EXPECT_EQ(row.target_entity(), target);
    session.document().destroy_entity(target);
    EXPECT_FALSE(row.target_entity());
    vulcal::scene::Scene foreign;
    EXPECT_FALSE(EditorContext(session, foreign.create_entity()).target_entity());
    EXPECT_EQ(EditorContext(session).target_entity(), selected);
}

struct SelfRemovingPlugin {
    static constexpr auto id = "self";
    EditorRegistry& registry_;
    void register_editor(PluginRegistration& r) {
        r.add_operator({ "self.remove", "Remove", {}, [this](const EditorContext&) {
            registry_.remove_plugin(id);
            return OperatorResult::Finished;
        } });
    }
};

TEST(EditorRegistry, ACallbackCannotInvalidateItselfAndExceptionsReleaseTheDispatchGuard) {
    EditorSession session;
    EditorRegistry registry(session);
    registry.add_plugin<SelfRemovingPlugin>(registry);
    EXPECT_THROW(registry.execute("self.remove", EditorContext(session)), std::logic_error);
    EXPECT_TRUE(registry.has_plugin("self"));
    EXPECT_TRUE(registry.remove_plugin("self"));
}

struct ToolsWindow {
    static constexpr auto id = "tools.window";
    void register_editor(PluginRegistration& r) {
        r.window({ .id_ = "tools", .title_ = "Tools", .default_open_ = false });
        r.panel({ "tools.main", "tools", Region::Content, [](auto&, const auto&) {} });
    }
};

struct ToolsExtension {
    static constexpr auto id = "tools.extension";
    std::function<void(PluginRegistration&)> install_;
    void register_editor(PluginRegistration& r) { install_(r); }
};

static_assert(!EditCallback<decltype([] { return OperatorResult::Cancelled; })>);

TEST(EditorRegistry, ScenePolicyGroupsNestedEditsAndReplaysDataAfterPluginRemoval) {
    EditorSession session;
    EditorContext ctx(session);
    EditorRegistry registry(session);
    int calls = 0;
    registry.add_plugin<ToolsExtension>([&](PluginRegistration& r) {
        r.add_operator({ .id_ = "tools.create", .label_ = "Create Pair",
            .execute_ = [&](const EditorContext& c) {
                ++calls;
                c.document().transaction("First", [&] { c.document().create_entity(); });
                c.document().create_entity();
                return OperatorResult::Finished;
            }, .transaction_ = TransactionPolicy::Scene });
    });
    EXPECT_FALSE(registry.poll("tools.create", ctx));
    EXPECT_EQ(registry.execute("tools.create", ctx), OperatorResult::Disabled);
    auto& doc = session.document();
    doc.set_scene(std::make_unique<vulcal::scene::Scene>());
    session.begin_play();
    EXPECT_FALSE(registry.poll("tools.create", ctx));
    EXPECT_EQ(registry.execute("tools.create", ctx), OperatorResult::Disabled);
    session.end_play();
    ASSERT_EQ(registry.execute("tools.create", ctx), OperatorResult::Finished);
    const auto id = session.selected_entity().get_component<vulcal::scene::IDComponent>().id_;
    EXPECT_EQ(doc.undo_label(), "Create Pair");
    ASSERT_TRUE(registry.remove_plugin(ToolsExtension::id));
    ASSERT_TRUE(doc.undo());
    EXPECT_TRUE(session.scene().registry().view<vulcal::scene::IDComponent>().empty());
    EXPECT_FALSE(doc.scene_dirty());
    ASSERT_TRUE(doc.redo());
    EXPECT_EQ(session.selected_entity(), session.scene().find_by_id(id));
    EXPECT_EQ(calls, 1);
}

TEST(EditorRegistry, ScenePolicyPreservesSelectionAndRedoOnCancelDisableThrowOrEmptyEdit) {
    EditorSession session;
    EditorContext ctx(session);
    EditorRegistry registry(session);
    auto& doc = session.document();
    doc.new_scene();
    const auto original = doc.create_entity();
    doc.create_entity();
    ASSERT_TRUE(doc.undo());
    OperatorResult result{};
    registry.add_plugin<ToolsExtension>([&](PluginRegistration& r) {
        r.add_operator({ .id_ = "tools.run", .label_ = "Try",
            .execute_ = [&](const EditorContext& c) {
                c.document().create_entity();
                if (result == OperatorResult::Finished) throw std::runtime_error("plugin error");
                return result;
            }, .transaction_ = TransactionPolicy::Scene });
        r.add_operator({ .id_ = "tools.empty", .label_ = "Empty",
            .execute_ = [](const EditorContext&) { return OperatorResult::Finished; },
            .transaction_ = TransactionPolicy::Scene });
    });
    EXPECT_THROW(registry.execute("tools.run", ctx), std::runtime_error);
    for (auto value: { OperatorResult::Cancelled, OperatorResult::Disabled }) {
        result = value;
        EXPECT_EQ(registry.execute("tools.run", ctx), value);
    }
    EXPECT_EQ(registry.execute("tools.empty", ctx), OperatorResult::Finished);
    EXPECT_EQ(session.selected_entity(), original);
    EXPECT_TRUE(doc.can_redo());
    EXPECT_TRUE(doc.undo());
    EXPECT_FALSE(doc.scene_dirty());
}

TEST(EditorRegistry, WindowVisibilityAndDependentPanelsAndToolbarArePluginScoped) {
    EditorSession session;
    const EditorContext ctx(session);
    EditorRegistry registry(session);
    auto& workspace = registry.workspace();
    registry.add_plugin<ToolsWindow>();
    ASSERT_EQ(registry.windows().size(), 1u);
    EXPECT_FALSE(registry.checked("view.tools", ctx));
    EXPECT_EQ(registry.execute("view.tools", ctx), OperatorResult::Finished);
    EXPECT_TRUE(workspace.is_open("tools"));
    workspace.reset_layout();
    EXPECT_FALSE(workspace.is_open("tools"));
    registry.add_plugin<ToolsExtension>([](PluginRegistration& r) {
        r.panel({ "tools.extra", "tools", Region::Footer, [](auto&, const auto&) {} });
    });
    EXPECT_THROW(registry.remove_plugin(ToolsWindow::id), std::invalid_argument);
    EXPECT_EQ(registry.panels().size(), 2u);
    ASSERT_TRUE(registry.remove_plugin(ToolsExtension::id));
    registry.add_plugin<ToolsExtension>([](PluginRegistration& r) { r.toolbar("view.tools"); });
    EXPECT_THROW(registry.remove_plugin(ToolsWindow::id), std::invalid_argument);
    ASSERT_EQ(registry.toolbar().size(), 1u);
    ASSERT_TRUE(registry.remove_plugin(ToolsExtension::id));
    ASSERT_TRUE(registry.remove_plugin(ToolsWindow::id));
    EXPECT_TRUE(registry.windows().empty());
    EXPECT_TRUE(registry.panels().empty());
    EXPECT_TRUE(registry.toolbar().empty());
    EXPECT_TRUE(registry.menus().empty());
    EXPECT_FALSE(registry.find("view.tools"));
}

TEST(EditorRegistry, InvalidWorkspaceContributionsDoNotPublishPartialWindowsOrOperators) {
    EditorSession session;
    EditorRegistry registry(session);
    registry.add_plugin<ToolsWindow>();
    auto attempt = [&](auto invalid) {
        EXPECT_THROW(registry.add_plugin<ToolsExtension>([&](PluginRegistration& r) {
            r.window({ "extra", "Extra" });
            invalid(r);
        }), std::invalid_argument);
        EXPECT_FALSE(registry.find_window("extra"));
        EXPECT_FALSE(registry.find("view.extra"));
        EXPECT_EQ(registry.windows().size(), 1u);
        EXPECT_EQ(registry.panels().size(), 1u);
        EXPECT_TRUE(registry.toolbar().empty());
    };
    attempt([](auto& r) { r.window({ "tools", "Duplicate" }); });
    attempt([](auto& r) { r.window({ "bad=id", "Invalid" }); });
    attempt([](auto& r) { r.panel({ "tools.main", "extra", Region::Content, [](auto&, const auto&) {} }); });
    attempt([](auto& r) { r.panel({ "missing", "unknown", Region::Header, [](auto&, const auto&) {} }); });
    attempt([](auto& r) { r.toolbar("unknown"); });
    attempt([](auto& r) { r.toolbar("view.tools"); r.toolbar("view.tools"); });
}

} // namespace
