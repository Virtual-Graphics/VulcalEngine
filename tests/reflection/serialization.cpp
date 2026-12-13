#include "serialization/reflected_yaml.h"

#include "asset/asset_id.h"
#include "reflection/registry.h"
#include "serialization/attributes.h"

#include <cstdint>
#include <glm/glm.hpp>
#include <gtest/gtest.h>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vulcal;
using serialization::read_yaml;
using serialization::write_yaml;

enum class Mode { Idle, Moving };

struct Player {
    std::string name_;
    bool active_ = false;
    std::int32_t score_ = 0;
    std::uint64_t ticks_ = 0;
    Mode mode_ = Mode::Idle;
    glm::vec2 velocity_{ 0.0f };
    asset::TextureAssetID icon_;
    float speed_ = 1.0f;
    std::vector<int> cache_;
};

TEST(ReflectionYAML, RoundTripsPlainObjectsUsingRegisteredNamesAndFullWidthIds) {
    reflect::Registry registry;
    registry.type<Mode>("game.mode").value("idle", Mode::Idle).value("in_motion", Mode::Moving);
    registry.type<Player>("game.player")
            .property("label", &Player::name_)
            .property("active", &Player::active_)
            .property("score", &Player::score_)
            .property("ticks", &Player::ticks_)
            .property("mode", &Player::mode_)
            .property("velocity", &Player::velocity_)
            .property("icon", &Player::icon_);

    constexpr auto max = std::numeric_limits<std::uint64_t>::max();
    const Player player{ "Pilot: 1", true, -20, max, Mode::Moving, { 1.5f, -2.0f }, asset::TextureAssetID{ max - 1 } };
    const auto node = YAML::Load(YAML::Dump(write_yaml(registry, player)));
    ASSERT_EQ(node.size(), 7u);
    EXPECT_EQ(node["label"].as<std::string>(), player.name_);
    EXPECT_EQ(node["mode"].as<std::string>(), "in_motion");
    EXPECT_EQ(node["icon"].as<std::uint64_t>(), max - 1);
    EXPECT_EQ(node["velocity"].Style(), YAML::EmitterStyle::Flow);

    Player loaded;
    read_yaml(registry, node, loaded);
    EXPECT_EQ(loaded.name_, player.name_);
    EXPECT_EQ(loaded.active_, player.active_);
    EXPECT_EQ(loaded.score_, player.score_);
    EXPECT_EQ(loaded.ticks_, player.ticks_);
    EXPECT_EQ(loaded.mode_, player.mode_);
    EXPECT_EQ(loaded.velocity_, player.velocity_);
    EXPECT_EQ(loaded.icon_, player.icon_);
}

TEST(ReflectionYAML, SkipsTransientFieldsAndOnlyDefaultsAbsentOptionalKeys) {
    reflect::Registry registry;
    registry.type<Player>("game.player")
            .property("speed", &Player::speed_, serialization::OptionalField{})
            .property("cache", &Player::cache_, reflect::ReadOnly{}, reflect::Transient{});
    Player player;
    player.speed_ = 3.5f;
    player.cache_ = { 7 };
    read_yaml(registry, YAML::Load("{cache: [1], future_key: 2}"), player);
    EXPECT_FLOAT_EQ(player.speed_, 3.5f);
    EXPECT_EQ(player.cache_, std::vector<int>{ 7 });
    const auto saved = write_yaml(registry, player);
    EXPECT_FALSE(saved["cache"]);
    EXPECT_FLOAT_EQ(saved["speed"].as<float>(), 3.5f);
    EXPECT_THROW(read_yaml(registry, YAML::Load("speed: invalid"), player), std::runtime_error);
    EXPECT_THROW(read_yaml(registry, YAML::Load("speed: null"), player), std::runtime_error);
}

TEST(ReflectionYAML, ReportsTypeAndPropertyOnInvalidInput) {
    reflect::Registry registry;
    registry.type<Player>("game.player").property("velocity", &Player::velocity_);
    Player player;
    EXPECT_THROW(read_yaml(registry, YAML::Load("[]"), player), std::runtime_error);
    for (const auto* text: { "{}", "velocity: [1]", "velocity: [1, invalid]" }) {
        SCOPED_TRACE(text);
        try {
            read_yaml(registry, YAML::Load(text), player);
            FAIL() << "Expected an invalid field to be rejected";
        } catch (const std::runtime_error& error) {
            EXPECT_TRUE(std::string_view(error.what()).contains("game.player.velocity")) << error.what();
        }
    }
}

TEST(ReflectionYAML, RejectsUnknownEnumNamesUnlessTheFieldOptsIntoFallback) {
    reflect::Registry registry;
    registry.type<Mode>("game.mode").value("idle", Mode::Idle).value("moving", Mode::Moving);
    registry.type<Player>("game.player").property("mode", &Player::mode_);
    Player player;
    EXPECT_THROW(read_yaml(registry, YAML::Load("mode: running"), player), std::runtime_error);
    player.mode_ = static_cast<Mode>(42);
    EXPECT_THROW(write_yaml(registry, player), std::runtime_error);
}

TEST(ReflectionYAML, ResolvesEnumOperationsFromTheSuppliedRegistryOnly) {
    reflect::Registry registry;
    registry.type<Player>("game.player").property("mode", &Player::mode_, serialization::EnumFallback{ "idle" });
    Player player;
    const auto node = YAML::Load("mode: go");
    EXPECT_THROW(write_yaml(registry, player), std::runtime_error);
    EXPECT_THROW(read_yaml(registry, node, player), std::runtime_error);

    registry.type<Mode>("game.mode").value("idle", Mode::Idle).value("go", Mode::Moving);
    read_yaml(registry, node, player);
    EXPECT_EQ(player.mode_, Mode::Moving);
    const Player& view = player;
    EXPECT_EQ(write_yaml(registry, view)["mode"].as<std::string>(), "go");
    EXPECT_THROW(read_yaml(registry, node, view), std::logic_error);
    read_yaml(registry, YAML::Load("mode: unknown"), player);
    EXPECT_EQ(player.mode_, Mode::Idle);
    EXPECT_THROW(read_yaml(registry, YAML::Load("mode: [invalid]"), player), std::runtime_error);
}

TEST(ReflectionYAML, RejectsUnsupportedAndReadOnlyFieldsInsteadOfLosingData) {
    reflect::Registry unsupported;
    unsupported.type<Player>("game.player").property("cache", &Player::cache_);
    Player player;
    EXPECT_THROW(write_yaml(unsupported, player), std::runtime_error);
    EXPECT_THROW(read_yaml(unsupported, YAML::Load("cache: []"), player), std::runtime_error);

    reflect::Registry read_only;
    read_only.type<Player>("game.player").property("speed", &Player::speed_, reflect::ReadOnly{});
    EXPECT_THROW(write_yaml(read_only, player), std::runtime_error);
    EXPECT_THROW(read_yaml(read_only, YAML::Load("speed: 12"), player), std::runtime_error);
    EXPECT_FLOAT_EQ(player.speed_, 1.0f);
}

} // namespace
