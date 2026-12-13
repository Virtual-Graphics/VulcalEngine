#include "vulcal_editor/core/editor_context.h"
#include "vulcal_editor/core/editor_registry.h"
#include "vulcal_editor/plugins/builtin_plugins.h"
#include "vulcal_editor/plugins/command_search.h"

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

TEST(EditorRegistry, OperatorDiscoveryPublishesOnlyCompleteRegistrationsInOrder) {
    std::vector<int> events;
    EditorSession session;
    EditorRegistry registry(session);
    registry.add_plugin<TestPlugin>(events);
    registry.add_plugin<ToolsWindow>();
    registry.add_plugin<ToolsExtension>([](PluginRegistration& r) {
        r.add_operator({ "tools.hidden", "No Menu", {}, [](const auto&) { return OperatorResult::Finished; } });
    });
    const auto view = registry.operators();
    const auto revision = registry.revision();
    ASSERT_EQ(view.size(), 3u);
    EXPECT_EQ(view[0], registry.find("test.run"));
    EXPECT_EQ(view[1], registry.find("view.tools"));
    EXPECT_EQ(view[2], registry.find("tools.hidden"));
    EXPECT_THROW(registry.add_plugin<BadPlugin>(BadPlugin::KeyConflict), std::invalid_argument);
    EXPECT_EQ(registry.revision(), revision);
    EXPECT_EQ(registry.operators().data(), view.data());
    ASSERT_TRUE(registry.remove_plugin(ToolsWindow::id));
    EXPECT_GT(registry.revision(), revision);
    ASSERT_EQ(registry.operators().size(), 2u);
    EXPECT_EQ(registry.operators().back()->id_, "tools.hidden");
    registry.clear();
    EXPECT_TRUE(registry.operators().empty());
}

TEST(CommandSearch, FindsUnboundCommandsAndWindowTogglesAndRanksOneRowPerOperator) {
    EditorSession session;
    EditorRegistry registry(session);
    registry.add_plugin<CommandSearchPlugin>();
    const auto query = [&](std::string_view text) { return command_search::search(registry.context(), text); };
    EXPECT_TRUE(query("").empty());
    registry.add_plugin<ToolsWindow>();
    registry.add_plugin<ToolsExtension>([](PluginRegistration& r) {
        const auto run = [](const EditorContext&) { return OperatorResult::Finished; };
        r.add_operator({ .id_ = "extras.pack", .label_ = "Bake", .execute_ = run, .description_ = "Cache geometry" });
        r.add_operator({ "extras.bake_maps", "Bake Textures", {}, run });
        r.add_operator({ "extras.invisible", "Rebake", {}, run });
        r.menu("Render", "extras.pack");
        r.popup("viewport", "extras.pack");
        r.bind(ImGuiKey_F5, "extras.pack");
    });
    EXPECT_EQ(query("   ").size(), 4u);
    const auto matches = query("BAKE");
    ASSERT_EQ(matches.size(), 3u);
    EXPECT_EQ(matches[0].op_->id_, "extras.pack");
    EXPECT_EQ(matches[1].op_->id_, "extras.bake_maps");
    EXPECT_EQ(matches[2].op_->id_, "extras.invisible");
    EXPECT_EQ(matches[0].category_, "Render");
    EXPECT_EQ(query("geometry  RENDER ").size(), 1u);
    EXPECT_EQ(query("EXTRAS.INVISIBLE").size(), 1u);
    EXPECT_EQ(query("view.tools").size(), 1u);
    EXPECT_TRUE(query("bake unrelated").empty());
    ASSERT_TRUE(registry.remove_plugin(ToolsExtension::id));
    EXPECT_TRUE(query("bake").empty());
}

TEST(CommandSearch, RequeriesContextAndKeepsBrokenPredicatesLocalToTheirRows) {
    EditorSession session;
    EditorRegistry registry(session);
    registry.add_plugin<HistoryPlugin>();
    registry.add_plugin<ToolsWindow>();
    registry.add_plugin<ToolsExtension>([](PluginRegistration& r) {
        const auto run = [](const EditorContext&) { return OperatorResult::Finished; };
        r.add_operator({ "err.poll", "Bad poll", [](const auto&) -> bool { throw std::runtime_error("poll error"); }, run });
        r.add_operator({ .id_ = "err.label", .label_ = "Bad label", .execute_ = run,
                         .context_label_ = [](const auto&) -> std::string { throw 1; } });
    });
    const auto query = [&](std::string_view text) { return command_search::search(registry.context(), text); };
    const auto broken = query("err.");
    ASSERT_EQ(broken.size(), 2u);
    EXPECT_FALSE(broken[0].state_.enabled_);
    EXPECT_FALSE(broken[1].state_.enabled_);
    EXPECT_EQ(broken[0].state_.label_, "Bad label");
    EXPECT_EQ(broken[1].state_.failure_, "poll error");
    ASSERT_EQ(query("undo").size(), 1u);
    EXPECT_FALSE(query("undo")[0].state_.enabled_);
    session.document().new_scene();
    session.document().create_entity();
    const auto undo = query("undo create");
    ASSERT_EQ(undo.size(), 1u);
    EXPECT_EQ(undo[0].state_.label_, "Undo Create Entity");
    EXPECT_TRUE(undo[0].state_.enabled_);
    ASSERT_EQ(query("view.tools").size(), 1u);
    EXPECT_FALSE(query("view.tools")[0].state_.checked_);
    registry.invoke("view.tools", registry.context());
    EXPECT_TRUE(query("view.tools")[0].state_.checked_);
}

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

struct RenameParams { std::string name_ = "Default"; };

TEST(EditorRegistry, TypedCallsIsolateDraftsAndOnlyTransactOnExecution) {
    using vulcal::scene::TagComponent;
    EditorSession session, foreign;
    EditorRegistry registry(session);
    auto& doc = session.document();
    doc.new_scene();
    const auto target = doc.create_entity();
    const auto original = target.get_component<TagComponent>().name_;
    const auto ctx = registry.context(target);
    bool fail = true;
    int prepared = 0;
    registry.add_plugin<ToolsExtension>([&](PluginRegistration& r) {
        r.parameter_types().type<RenameParams>("Rename").property("name", &RenameParams::name_);
        r.add_operator<RenameParams>({ .id_ = "tools.rename", .label_ = "Rename",
            .execute_ = [&](const EditorContext& c, const RenameParams& p) {
                EXPECT_EQ(&c.operators(), &registry);
                EXPECT_EQ(&c.interaction(), &registry.interaction());
                c.document().set_component(c.target_entity(), TagComponent{ p.name_ });
                if (fail) throw std::runtime_error("retry");
                return OperatorResult::Finished;
            }, .transaction_ = TransactionPolicy::Scene, .invoke_ = Invoke::PropertiesDialog,
            .prepare_ = [&](const EditorContext&, RenameParams& p) {
                EXPECT_EQ(p.name_, "Default");
                p.name_ = "Draft " + std::to_string(++prepared);
                return true;
            } });
    });
    EXPECT_FALSE(session.schema().registry().find<RenameParams>());
    EXPECT_THROW(registry.execute("tools.rename", ctx, 3), std::invalid_argument);
    EXPECT_EQ(registry.execute("tools.rename", EditorContext(foreign), RenameParams{}), OperatorResult::Disabled);
    EXPECT_EQ(registry.invoke("tools.rename", ctx), OperatorResult::Pending);
    EXPECT_EQ(registry.invoke("tools.rename", ctx), OperatorResult::Disabled);
    registry.cancel_operator();
    EXPECT_EQ(registry.invoke("tools.rename", ctx), OperatorResult::Pending);
    EXPECT_THROW(registry.confirm_operator(), std::runtime_error);
    EXPECT_EQ(registry.pending_operator(), "tools.rename");
    EXPECT_EQ(target.get_component<TagComponent>().name_, original);
    fail = false;
    EXPECT_EQ(registry.execute("tools.rename", ctx, RenameParams{ "Preset" }), OperatorResult::Finished);
    EXPECT_EQ(target.get_component<TagComponent>().name_, "Preset");
    session.select({});
    EXPECT_EQ(registry.confirm_operator(), OperatorResult::Finished);
    EXPECT_EQ(target.get_component<TagComponent>().name_, "Draft 2");
    EXPECT_EQ(doc.undo_label(), "Rename");
    EXPECT_EQ(registry.invoke("tools.rename", ctx, RenameParams{ "Prefilled" }), OperatorResult::Pending);
    ASSERT_EQ(registry.confirm_operator(), OperatorResult::Finished);
    EXPECT_EQ(prepared, 2);
    EXPECT_EQ(target.get_component<TagComponent>().name_, "Prefilled");
    ASSERT_TRUE(doc.undo());
    EXPECT_TRUE(registry.remove_plugin(ToolsExtension::id));
    ASSERT_TRUE(doc.undo());
    EXPECT_EQ(target.get_component<TagComponent>().name_, "Preset");
    ASSERT_TRUE(doc.undo());
    EXPECT_EQ(target.get_component<TagComponent>().name_, original);
    ASSERT_TRUE(doc.redo());
    ASSERT_TRUE(doc.redo());
    EXPECT_EQ(target.get_component<TagComponent>().name_, "Draft 2");
}

TEST(EditorRegistry, DeferredCallsRejectLostTargetsChangedDocumentsPlayAndDisabledPoll) {
    EditorSession session;
    EditorRegistry registry(session);
    auto& doc = session.document();
    doc.new_scene();
    bool enabled = true;
    int executed = 0;
    registry.add_plugin<ToolsExtension>([&](PluginRegistration& r) {
        r.add_operator({ .id_ = "tools.confirm", .label_ = "Confirm",
            .poll_ = [&](const auto&) { return enabled; },
            .execute_ = [&](const auto&) { ++executed; return OperatorResult::Finished; }, .invoke_ = Invoke::Confirm });
    });
    const auto other = doc.create_entity();
    const auto target = doc.create_entity();
    const auto start = [&] { EXPECT_EQ(registry.invoke("tools.confirm", registry.context()), OperatorResult::Pending); };
    start();
    session.select(other);
    doc.destroy_entity(target);
    EXPECT_EQ(registry.confirm_operator(), OperatorResult::Disabled);
    start();
    enabled = false;
    EXPECT_EQ(registry.confirm_operator(), OperatorResult::Disabled);
    enabled = true;
    start();
    session.begin_play();
    session.end_play();
    EXPECT_TRUE(registry.pending_operator().empty());
    start();
    doc.new_scene();
    EXPECT_EQ(registry.confirm_operator(), OperatorResult::Disabled);
    start();
    registry.add_plugin<ToolsWindow>();
    EXPECT_TRUE(registry.remove_plugin(ToolsWindow::id));
    EXPECT_EQ(registry.pending_operator(), "tools.confirm");
    EXPECT_TRUE(registry.remove_plugin(ToolsExtension::id));
    EXPECT_TRUE(registry.pending_operator().empty());
    EXPECT_EQ(executed, 0);
}

TEST(EditorRegistry, InvalidParameterRegistrationAndRejectedUnloadDoNotDisturbTheDraft) {
    EditorSession session;
    EditorRegistry registry(session);
    EXPECT_THROW(registry.add_plugin<ToolsExtension>([](PluginRegistration& r) {
        r.add_operator<RenameParams>({ .id_ = "tools.bad", .label_ = "Bad",
            .execute_ = [](const auto&, const auto&) { return OperatorResult::Finished; }, .invoke_ = Invoke::PropertiesDialog });
    }), std::invalid_argument);
    EXPECT_FALSE(registry.find("tools.bad"));
    registry.add_plugin<ToolsExtension>([](PluginRegistration& r) {
        r.add_operator({ .id_ = "test.run", .label_ = "Run",
            .execute_ = [](const auto&) { return OperatorResult::Finished; }, .invoke_ = Invoke::Confirm });
    });
    std::vector<int> events;
    registry.add_plugin<Extension>(events);
    ASSERT_EQ(registry.invoke("test.run", registry.context()), OperatorResult::Pending);
    EXPECT_THROW(registry.remove_plugin(ToolsExtension::id), std::invalid_argument);
    EXPECT_EQ(registry.confirm_operator(), OperatorResult::Finished);
    registry.clear();
}

} // namespace
