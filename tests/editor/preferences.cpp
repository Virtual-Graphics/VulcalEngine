#include "vulcal_editor/core/editor_registry.h"
#include "serialization/attributes.h"
#include "base/uuid.h"

#include <gtest/gtest.h>

namespace {
using namespace editor;

struct Navigation {
    float speed_ = 5;
    bool invert_ = false;
};

struct Tools {
    static constexpr auto id = "test.tools";
    Navigation prefs_;
    int applied_ = 0;
    void register_editor(PluginRegistration& r) {
        r.types().type<Navigation>("navigation")
            .property("speed", &Navigation::speed_)
            .property("invert", &Navigation::invert_, vulcal::serialization::OptionalField{});
        r.preferences(prefs_, { .category_ = "Input", .title_ = "Camera", .on_change_ = [this] { ++applied_; } },
            [](const Navigation& draft) {
                if (!(draft.speed_ > 0 && draft.speed_ <= 100)) throw std::invalid_argument("Out of range");
            });
    }
};

struct Duplicate : Tools { static constexpr auto id = "test.duplicate"; };

struct Other {
    static constexpr auto id = "test.other";
    struct Options { bool enabled_ = true; } options_;
    void register_editor(PluginRegistration& r) {
        r.types().type<Options>("other").property("enabled", &Options::enabled_);
        r.preferences(options_, { "Input", "Other" });
    }
};

struct UserPreferences : testing::Test {
    const std::filesystem::path root = std::filesystem::temp_directory_path() / ("ve-prefs-" + base::UUID::generate().to_string());
    const std::filesystem::path file = root / "preferences.yaml";
    EditorSession session;
    EditorRegistry registry{ session };
    Preferences& prefs = registry.preferences();
    void TearDown() override { std::filesystem::remove_all(root); }
};

TEST_F(UserPreferences, TypedReadOnlyLookupAndAtomicEditsSurviveProviderReplacement) {
    const auto ctx = registry.context();
    static_assert(std::is_same_v<decltype(ctx.preferences().get<Navigation>()), const Navigation&>);
    EXPECT_EQ(ctx.preferences().find<Navigation>(), nullptr);
    EXPECT_THROW(ctx.preferences().get<Navigation>(), std::out_of_range);
    auto& tools = registry.add_plugin<Tools>();
    EXPECT_EQ(ctx.preferences().find<Navigation>(), &tools.prefs_);
    EXPECT_EQ(tools.applied_, 1);
    EXPECT_THROW(registry.add_plugin<Duplicate>(), std::invalid_argument);
    EXPECT_FALSE(registry.has_plugin(Duplicate::id));
    EXPECT_THROW(prefs.set(Navigation{ -1, true }), std::invalid_argument);
    EXPECT_FALSE(tools.prefs_.invert_);
    EXPECT_FALSE(prefs.dirty());
    EXPECT_EQ(tools.applied_, 1);
    prefs.set(Navigation{ 15, true });
    EXPECT_EQ(tools.applied_, 2);
    EXPECT_FALSE(registry.workspace().dirty());
    EXPECT_FALSE(session.document().scene_dirty());
    EXPECT_FALSE(session.document().can_undo());
    ASSERT_TRUE(registry.remove_plugin(Tools::id));
    EXPECT_EQ(ctx.preferences().find<Navigation>(), nullptr);
    EXPECT_EQ(registry.add_plugin<Tools>().prefs_.speed_, 15);
    prefs.reset(Tools::id);
    EXPECT_EQ(prefs.get<Navigation>().speed_, 5);
    EXPECT_FALSE(prefs.get<Navigation>().invert_);
}

TEST_F(UserPreferences, DebouncedSaveIsIndependentOfWorkspaceAndPreservesAbsentProviders) {
    prefs.initialize(root);
    registry.add_plugin<Tools>();
    prefs.set(Navigation{ 10 });
    prefs.update(1.5f);
    prefs.set(Navigation{ 11 });
    registry.workspace().request({ WorkspaceAction::New, {}, "Other" });
    registry.workspace().update(5);
    EXPECT_EQ(prefs.get<Navigation>().speed_, 11);
    prefs.update(1);
    EXPECT_FALSE(std::filesystem::exists(file));
    ASSERT_TRUE(registry.remove_plugin(Tools::id));
    prefs.update(1);
    EXPECT_FALSE(prefs.dirty());
    ASSERT_TRUE(std::filesystem::exists(file));
    EditorRegistry restarted(session);
    restarted.add_plugin<Other>();
    restarted.preferences().initialize(root);
    restarted.preferences().set(Other::Options{ false });
    restarted.preferences().flush();
    EditorRegistry reloaded(session);
    reloaded.add_plugin<Tools>();
    reloaded.preferences().initialize(root);
    EXPECT_EQ(reloaded.preferences().get<Navigation>().speed_, 11);
    EXPECT_FALSE(reloaded.add_plugin<Other>().options_.enabled_);
}

TEST_F(UserPreferences, ProtectsIncompatibleSectionsUntilExplicitReset) {
    settings::write_atomic(file, R"(version: 1
plugins:
  test.tools: {version: 5, data: {future: untouched}}
  test.other: {version: 1, data: {enabled: false}}
)");
    prefs.initialize(root);
    registry.add_plugin<Tools>();
    registry.add_plugin<Other>();
    EXPECT_TRUE(registry.interaction().take_error());
    EXPECT_FALSE(prefs.get<Other::Options>().enabled_);
    EXPECT_EQ(prefs.get<Navigation>().speed_, 5);
    EXPECT_THROW(prefs.set(Navigation{ 20 }), std::logic_error);
    prefs.set(Other::Options{ true });
    prefs.flush();
    const auto doc = YAML::Load(settings::read(file));
    EXPECT_EQ(doc["plugins"][Tools::id]["data"]["future"].as<std::string>(), "untouched");
    prefs.reset(Tools::id);
    prefs.set(Navigation{ 9 });
    prefs.flush();
    EXPECT_EQ(YAML::Load(settings::read(file))["plugins"][Tools::id]["version"].as<int>(), 1);
}

TEST_F(UserPreferences, ValidatesLoadsAndDefaultsMissingOptionalFields) {
    settings::write_atomic(file, "version: 1\nplugins: {test.tools: {version: 1, data: {speed: 20}}}");
    registry.add_plugin<Tools>();
    prefs.initialize(root);
    EXPECT_EQ(prefs.get<Navigation>().speed_, 20);
    EXPECT_FALSE(prefs.get<Navigation>().invert_);
    settings::write_atomic(file, "version: 1\nplugins: {test.tools: {version: 1, data: {speed: .nan, invert: true}}}");
    EditorRegistry restarted(session);
    restarted.preferences().initialize(root);
    const auto& tools = restarted.add_plugin<Tools>();
    EXPECT_TRUE(restarted.interaction().take_error());
    EXPECT_EQ(tools.prefs_.speed_, 5);
    EXPECT_FALSE(tools.prefs_.invert_);
}

TEST_F(UserPreferences, DamagedStoreIsNotOverwrittenEvenOnShutdown) {
    settings::write_atomic(file, "version: 999");
    EXPECT_THROW(prefs.initialize(root), std::runtime_error);
    EXPECT_FALSE(prefs.persistent());
    registry.add_plugin<Tools>();
    prefs.set(Navigation{ 10 });
    prefs.flush();
    EXPECT_EQ(settings::read(file), "version: 999");
}

TEST_F(UserPreferences, FailedWriteRetriesWithoutRepeatedDialogs) {
    prefs.initialize(root);
    registry.add_plugin<Tools>();
    std::filesystem::create_directories(file);
    prefs.set(Navigation{ 12 });
    prefs.update(2);
    EXPECT_TRUE(prefs.save_failed());
    EXPECT_TRUE(registry.interaction().take_error());
    prefs.update(10);
    EXPECT_FALSE(registry.interaction().take_error());
    std::filesystem::remove(file);
    prefs.update(9);
    EXPECT_TRUE(prefs.dirty());
    prefs.update(1);
    EXPECT_FALSE(prefs.save_failed());
    EXPECT_FALSE(prefs.dirty());
    EXPECT_TRUE(std::filesystem::is_regular_file(file));
}

} // namespace
