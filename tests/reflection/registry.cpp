#include "reflection/registry.h"

#include <cstdint>
#include <gtest/gtest.h>
#include <limits>
#include <stdexcept>
#include <string>

namespace {

using namespace vulcal::reflect;

struct Health {
    float current_ = 100.0f;
    float maximum_ = 100.0f;
};
struct Settings {};

enum class Mode : std::int8_t { Auto = -1, Off = 0, On = 1 };
enum class Flags : std::uint64_t { All = std::numeric_limits<std::uint64_t>::max() };

TEST(ReflectionRegistry, LooksUpExplicitIdsAndNativeTypesWithinOneRegistry) {
    Registry registry;
    auto health = registry.type<Health>("game.health");
    registry.type<Settings>("game.settings");
    health.display_name("Health").category("Gameplay").property("current", &Health::current_).property("max", &Health::maximum_);

    const auto& type = registry.get<Health>();
    EXPECT_EQ(&type, registry.find("game.health"));
    EXPECT_EQ(&type, &registry.get("game.health"));
    EXPECT_EQ(&type, registry.find(type.native_type()));
    EXPECT_FALSE(type.is_enum());
    ASSERT_EQ(registry.types().size(), 2u);
    EXPECT_EQ(registry.types().front().id(), "game.health");
    EXPECT_EQ(registry.types().back().id(), "game.settings");
    ASSERT_TRUE(type.attributes().has<DisplayName>());
    EXPECT_EQ(type.attributes().find<DisplayName>()->value_, "Health");
    ASSERT_TRUE(type.attributes().has<Category>());
    EXPECT_EQ(type.attributes().find<Category>()->value_, "Gameplay");
    ASSERT_EQ(type.properties().size(), 2u);
    EXPECT_EQ(type.properties()[0].name(), "current");
    EXPECT_EQ(type.properties()[1].name(), "max");
    EXPECT_EQ(type.find_property("max"), &type.get_property("max"));

    Registry other;
    EXPECT_EQ(other.find<Health>(), nullptr);
    EXPECT_EQ(other.find("game.health"), nullptr);
    other.type<Health>("other.health");
    EXPECT_EQ(registry.get<Health>().id(), "game.health");
}

TEST(ReflectionRegistry, DistinguishesMissingLookupsFromRegistrationErrors) {
    Registry registry;
    EXPECT_EQ(registry.find("missing"), nullptr);
    EXPECT_THROW(registry.get("missing"), std::out_of_range);
    EXPECT_THROW(registry.get<Health>(), std::out_of_range);
    EXPECT_THROW(registry.type<Health>(""), std::invalid_argument);
    auto health = registry.type<Health>("game.health");
    EXPECT_THROW(registry.type<Health>("different.id"), std::invalid_argument);
    EXPECT_THROW(registry.type<Settings>("game.health"), std::invalid_argument);
    EXPECT_EQ(registry.types().size(), 1u);
    EXPECT_EQ(registry.find<Settings>(), nullptr);

    const auto& type = registry.get<Health>();
    EXPECT_EQ(type.find_property("absent"), nullptr);
    EXPECT_THROW(type.get_property("absent"), std::out_of_range);
    EXPECT_THROW(health.property("", &Health::current_), std::invalid_argument);
    float Health::* missing = nullptr;
    EXPECT_THROW(health.property("missing", missing), std::invalid_argument);
    health.property("current", &Health::current_);
    EXPECT_THROW(health.property("current", &Health::maximum_), std::invalid_argument);
    EXPECT_EQ(type.properties().size(), 1u);
    Health player;
    type.get_property("current").set(player, 12.0f);
    EXPECT_FLOAT_EQ(player.current_, 12.0f);
    EXPECT_FLOAT_EQ(player.maximum_, 100.0f);
}

TEST(ReflectionRegistry, PreservesEnumIdentityNamesAndFullUnderlyingRange) {
    Registry registry;
    registry.type<Mode>("mode").value("auto", Mode::Auto).value("off", Mode::Off).value("on", Mode::On);
    registry.type<Flags>("flags").value("all", Flags::All);
    const auto& mode = registry.get<Mode>();
    ASSERT_TRUE(mode.is_enum());
    ASSERT_EQ(mode.values().size(), 3u);
    EXPECT_EQ(mode.values()[0].name(), "auto");
    EXPECT_EQ(mode.enum_name(Mode::Auto), "auto");
    EXPECT_EQ(mode.enum_value<Mode>("on"), Mode::On);
    EXPECT_EQ(registry.get<Flags>().enum_value<Flags>("all"), Flags::All);
    EXPECT_THROW(mode.enum_value<Flags>("on"), std::invalid_argument);
    EXPECT_THROW(mode.enum_name(Flags::All), std::invalid_argument);
    EXPECT_THROW(mode.enum_name(static_cast<Mode>(42)), std::out_of_range);
    EXPECT_THROW(mode.enum_value<Mode>("missing"), std::out_of_range);
}

TEST(ReflectionRegistry, RejectsAmbiguousEnumMappings) {
    Registry registry;
    auto mode = registry.type<Mode>("mode");
    mode.value("on", Mode::On);
    EXPECT_THROW(mode.value("", Mode::Off), std::invalid_argument);
    EXPECT_THROW(mode.value("on", Mode::Off), std::invalid_argument);
    EXPECT_THROW(mode.value("enabled", Mode::On), std::invalid_argument);
    EXPECT_EQ(registry.get<Mode>().values().size(), 1u);
}

} // namespace
