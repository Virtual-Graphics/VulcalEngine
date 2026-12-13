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

} // namespace
