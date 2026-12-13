#include "reflection/registry.h"

#include <concepts>
#include <gtest/gtest.h>
#include <stdexcept>
#include <string>

namespace {

using namespace vulcal::reflect;

enum class Mode { Active, Paused };

struct Player {
    float health_ = 100.0f;
    std::string name_ = "Player";
    Mode mode_ = Mode::Active;
    const int level_ = 1;
};

struct Other {
    float health_ = 100.0f;
};

template<typename T>
concept WritableHealth = requires(const PropertyInfo& property, T& object) { property.set(object, 0.0f); };

static_assert(WritableHealth<Player>);
static_assert(!WritableHealth<const Player>);
static_assert(!std::constructible_from<ValueRef, Player&&>);
static_assert(!std::constructible_from<ValueRef, const Player&&>);

TEST(ReflectionProperty, RuntimeBindingPreservesTypeIdentityAndConstness) {
    Registry registry;
    registry.type<Player>("player").property("health", &Player::health_).property("level", &Player::level_);
    Player player;
    const ValueRef object = player;
    const auto& type = registry.get(object.type());
    const auto& health = type.get_property("health");
    const auto field = health.bind(object);
    EXPECT_EQ(field.type(), typeid(float));
    EXPECT_EQ(&field.get<float>(), &player.health_);
    field.set(34.0f);
    EXPECT_FLOAT_EQ(player.health_, 34.0f);
    EXPECT_THROW(field.set(1), std::invalid_argument);
    EXPECT_THROW(field.get<int>(), std::invalid_argument);

    const Player& view = player;
    const auto read_only = health.bind(view);
    EXPECT_TRUE(read_only.read_only());
    EXPECT_THROW(read_only.set(0.0f), std::logic_error);
    EXPECT_TRUE(type.get_property("level").bind(object).read_only());
    EXPECT_FALSE(object.read_only());
    const auto locked = health.bind(object.as_read_only());
    EXPECT_EQ(&locked.get<float>(), &player.health_);
    EXPECT_THROW(locked.set(0.0f), std::logic_error);
    EXPECT_FALSE(field.read_only());
    Other other;
    EXPECT_THROW(health.bind(other), std::invalid_argument);
}

TEST(ReflectionProperty, ReadsAndWritesTheSuppliedInstanceWithNoValueCopiesOnRead) {
    Registry registry;
    registry.type<Player>("player")
            .property("health", &Player::health_)
            .property("name", &Player::name_)
            .property("mode", &Player::mode_);

    Player first;
    Player second;
    const Player& view = first;
    const auto& type = registry.get<Player>();
    const auto& health = type.get_property("health");
    const auto& name = type.get_property("name");
    const auto& mode = type.get_property("mode");
    EXPECT_EQ(health.type(), std::type_index(typeid(float)));
    health.set(first, 80.0f);
    EXPECT_FLOAT_EQ(first.health_, 80.0f);
    EXPECT_FLOAT_EQ(health.get<float>(second), 100.0f);
    first.health_ = 45.0f;
    EXPECT_FLOAT_EQ(health.get<float>(view), 45.0f);
    name.set(first, std::string("Ada"));
    EXPECT_EQ(first.name_, "Ada");
    EXPECT_EQ(&name.get<std::string>(view), &first.name_);
    mode.set(first, Mode::Paused);
    EXPECT_EQ(mode.get<Mode>(view), Mode::Paused);
}

TEST(ReflectionProperty, ResolvesEnumMetadataFromAnEnumeratedProperty) {
    Registry registry;
    registry.type<Player>("player").property("mode", &Player::mode_);
    registry.type<Mode>("mode").value("active", Mode::Active).value("paused", Mode::Paused);

    const auto& property = registry.get("player").properties().front();
    const auto* type = registry.find(property.type());
    ASSERT_NE(type, nullptr);
    ASSERT_TRUE(type->is_enum());
    Player player;
    const auto field = property.bind(player);
    EXPECT_EQ(type->enum_name(field), "active");
    EXPECT_TRUE(type->values().front().matches(field));
    EXPECT_EQ(type->find_value("missing"), nullptr);
    const auto& paused = type->get_value("paused");
    paused.apply(field);
    EXPECT_EQ(player.mode_, Mode::Paused);
    EXPECT_TRUE(paused.matches(field));
    EXPECT_THROW(paused.apply(player.health_), std::invalid_argument);
    const Player& view = player;
    EXPECT_THROW(paused.apply(property.bind(view)), std::logic_error);
}

TEST(ReflectionProperty, RejectsWrongOwnerAndImplicitValueConversions) {
    Registry registry;
    registry.type<Player>("player").property("health", &Player::health_);
    const auto& health = registry.get<Player>().get_property("health");
    Player player;
    Other other;
    EXPECT_THROW(health.get<float>(other), std::invalid_argument);
    EXPECT_THROW(health.set(other, 1.0f), std::invalid_argument);
    EXPECT_THROW(health.get<int>(player), std::invalid_argument);
    EXPECT_THROW(health.set(player, 42), std::invalid_argument);
    EXPECT_FLOAT_EQ(player.health_, 100.0f);
    EXPECT_FLOAT_EQ(other.health_, 100.0f);
}

TEST(ReflectionProperty, EnforcesExplicitAndNativeReadOnlyProperties) {
    Registry registry;
    registry.type<Player>("player").property("health", &Player::health_, ReadOnly{}).property("level", &Player::level_);
    const auto& type = registry.get<Player>();
    const auto& health = type.get_property("health");
    const auto& level = type.get_property("level");
    Player player;
    static_assert(std::same_as<decltype(health.get<float>(player)), const float&>);
    EXPECT_TRUE(health.read_only());
    EXPECT_TRUE(level.read_only());
    EXPECT_TRUE(health.bind(player).read_only());
    EXPECT_THROW(health.set(player, 0.0f), std::logic_error);
    EXPECT_THROW(level.set(player, 2), std::logic_error);
    EXPECT_FLOAT_EQ(health.get<float>(player), 100.0f);
    EXPECT_EQ(level.get<int>(player), 1);
}

TEST(ReflectionProperty, MetadataIsTypedAndDoesNotClampValues) {
    struct Unit {
        std::string symbol_;
    };
    Registry registry;
    auto player_type = registry.type<Player>("player");
    player_type.property("health", &Player::health_, Range{ 0, 100 }, Step{ 0.5 }, Script{}, Unit{ "HP" });
    EXPECT_THROW(player_type.property("name", &Player::name_, Script{}, Script{}), std::invalid_argument);
    const auto& type = registry.get<Player>();
    ASSERT_EQ(type.properties().size(), 1u);
    const auto& health = type.get_property("health");
    const auto& attrs = health.attributes();
    EXPECT_TRUE(attrs.has<Script>());
    EXPECT_FALSE(attrs.has<Transient>());
    ASSERT_NE(attrs.find<Range>(), nullptr);
    EXPECT_EQ(attrs.find<Range>()->min_, 0);
    EXPECT_EQ(attrs.find<Range>()->max_, 100);
    ASSERT_NE(attrs.find<Step>(), nullptr);
    EXPECT_EQ(attrs.find<Step>()->value_, 0.5);
    ASSERT_NE(attrs.find<Unit>(), nullptr);
    EXPECT_EQ(attrs.find<Unit>()->symbol_, "HP");
    Player player;
    health.set(player, 125.0f);
    EXPECT_FLOAT_EQ(player.health_, 125.0f);
}

} // namespace
