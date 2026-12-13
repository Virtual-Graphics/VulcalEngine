#include "scene/scene_schema.h"
#include "script/lua/lua_script_backend.h"

#include <cstdint>
#include <gtest/gtest.h>
#include <limits>
#include <string>

namespace {
using namespace vulcal;
using namespace vulcal::reflect;

enum class Mode : std::uint64_t { Idle = 5, Running = UINT64_MAX };

struct Stats {
    float health_ = 80;
    double elapsed_ = 0;
    bool alive_ = true;
    std::string title_ = "Test";
    Mode mode_ = Mode::Idle;
    glm::vec3 target_{ 0 };
    std::int32_t delta_ = 0;
    std::uint32_t count_ = 0;
    std::int64_t score_ = 0;
    std::uint64_t ticks_ = 0;
    float secret_ = 42;
    float limit_ = 100;
    float computed_ = 7;
};

class ReflectionLua : public testing::Test {
protected:
    void SetUp() override {
        schema_.registry().type<Mode>("game.mode").value("idle", Mode::Idle).value("running", Mode::Running);
        schema_.component<Stats>("game.stats", "stats")
                .attribute(ScriptAttachable{})
                .property("health", &Stats::health_, Script{}, Range{ 0, 100 })
                .property("elapsed", &Stats::elapsed_, Script{}, Transient{})
                .property("alive", &Stats::alive_, Script{})
                .property("title", &Stats::title_, Script{}, Hidden{})
                .property("mode", &Stats::mode_, Script{})
                .property("target", &Stats::target_, Script{})
                .property("delta", &Stats::delta_, Script{})
                .property("count", &Stats::count_, Script{})
                .property("score", &Stats::score_, Script{})
                .property("ticks", &Stats::ticks_, Script{})
                .property("secret", &Stats::secret_)
                .property("limit", &Stats::limit_, Script{ .read_only_ = true })
                .property("computed", &Stats::computed_, Script{}, ReadOnly{}, Transient{});
        entity_.add_component<Stats>();
    }

    auto load(std::string_view source) {
        return backend_.create_source({ scene_, entity_, schema_ }, source, "reflection.lua");
    }

    scene::SceneSchema schema_;
    scene::Scene scene_;
    scene::Entity entity_ = scene_.create_entity("Player");
    script::lua::LuaScriptBackend backend_;
};

TEST_F(ReflectionLua, ReadsAndWritesNativeFieldsAndEnumNamesAcrossCallbacks) {
    auto instance = load(R"(
        local stats = assert(entity:get_component('stats'))
        assert(stats.title == 'Test' and stats.mode == 'idle' and stats.alive)
        function on_create()
            stats.title = 'new\0name'
            stats.mode = 'running'
            stats.health = 110 -- Range is an editor hint
            stats.alive = false
            local position = stats.target
            position[2] = 42
            assert(stats.target[2] == 0)
            stats.target = position
        end
        function on_update(dt)
            assert(stats.mode == 'running' and not stats.alive and stats.target[2] == 42)
            stats.elapsed = stats.elapsed + dt
            stats.health = stats.health - 1
        end
    )");
    instance->on_create();
    auto& stats = entity_.get_component<Stats>();
    EXPECT_EQ(stats.title_, std::string("new\0name", 8));
    EXPECT_EQ(stats.mode_, Mode::Running);
    EXPECT_FALSE(stats.alive_);
    EXPECT_FLOAT_EQ(stats.health_, 110);
    stats.health_ = 30;
    instance->on_update(0.5f);
    EXPECT_FLOAT_EQ(stats.health_, 29);
    EXPECT_DOUBLE_EQ(stats.elapsed_, 0.5);
    EXPECT_EQ(stats.target_, glm::vec3(0, 42, 0));
}

TEST_F(ReflectionLua, IntegersRoundTripWithoutDoubleConversionOrOverflow) {
    load(R"(
        local s = entity:get_component('stats')
        s.delta = -2147483648
        s.count = 4294967295
        s.score = -9007199254740993
        s.ticks = '18446744073709551615'
        assert(s.delta == -2147483648 and s.count == 4294967295)
        assert(s.score == -9007199254740993 and s.ticks == '18446744073709551615')
        assert(not pcall(function() s.count = -1 end))
        assert(not pcall(function() s.count = 4294967296 end))
        assert(not pcall(function() s.delta = 1.5 end))
        assert(not pcall(function() s.score = 1e30 end))
        assert(not pcall(function() s.ticks = '18446744073709551616' end))
    )");
    const auto& stats = entity_.get_component<Stats>();
    EXPECT_EQ(stats.delta_, std::numeric_limits<std::int32_t>::min());
    EXPECT_EQ(stats.count_, std::numeric_limits<std::uint32_t>::max());
    EXPECT_EQ(stats.score_, -9007199254740993LL);
    EXPECT_EQ(stats.ticks_, std::numeric_limits<std::uint64_t>::max());
}

TEST_F(ReflectionLua, RejectsPrivateReadOnlyAndInvalidWritesWithoutPartialChanges) {
    load(R"(
        local s = entity:get_component('stats')
        local function denied(key, value)
            local ok, msg = pcall(function() s[key] = value end)
            assert(not ok and tostring(msg):find('game.stats.' .. key, 1, true), tostring(msg))
        end
        assert(s.computed == 7 and s.limit == 100)
        assert(not pcall(function() return s.secret end))
        denied('secret', 0)
        denied('computed', 0)
        denied('limit', 0)
        denied('unknown', 0)
        denied('health', '30')
        denied('health', 1e50)
        denied('health', math.huge)
        denied('alive', 0)
        denied('title', 12)
        denied('mode', 'no_such_mode')
        denied('mode', 5)
        denied('target', {1, 2, 0/0})
        denied('target', {1, 2, 3, 4})
        denied('target', {[1]=1, [3]=3})
        denied('target', setmetatable({1, 2}, {__index = function() return 3 end}))
    )");
    const auto& stats = entity_.get_component<Stats>();
    EXPECT_EQ(stats.health_, 80);
    EXPECT_TRUE(stats.alive_);
    EXPECT_EQ(stats.title_, "Test");
    EXPECT_EQ(stats.mode_, Mode::Idle);
    EXPECT_EQ(stats.target_, glm::vec3(0));
    EXPECT_EQ(stats.secret_, 42);
    EXPECT_EQ(stats.limit_, 100);
    EXPECT_EQ(stats.computed_, 7);
}

TEST_F(ReflectionLua, SceneQueriesAndStructuralOperationsShareSchemaAndResolveLiveSlots) {
    load(R"(
        local player = scene:find('Player')
        assert(player:has_component('stats') and not player:has_component('missing'))
        assert(scene:find_by_id(player.id):get_component('stats').health == 80)
        local original = player:get_component('stats')
        local other = scene:create_entity('Other')
        assert(other:get_component('stats') == nil)
        local current = other:add_component('stats')
        current.health = 15
        assert(not pcall(function() other:add_component('stats') end))
        assert(player:remove_component('stats')) -- EnTT can move the other instance into this slot
        assert(not player:remove_component('stats'))
        assert(not pcall(function() original.health = 1 end))
        assert(current.health == 15)
        for _, e in ipairs(scene:entities()) do
            if e:has_component('stats') then e:get_component('stats').health = 13 end
        end
        assert(current.health == 13)
        other:destroy()
        local replacement = scene:create_entity('Replacement')
        replacement:add_component('stats')
        assert(not pcall(function() return current.health end))
        assert(not pcall(function() current.health = 1 end))
        assert(replacement:get_component('stats').health == 80)
    )");
    EXPECT_FALSE(entity_.has_component<Stats>());
}

TEST_F(ReflectionLua, EntityHandlesOutliveTemporaryEnumerationAndLuaGarbageCollection) {
    auto instance = load(R"(
        local saved
        do
            local all = scene:entities()
            assert(type(all) == 'table')
            for _, e in ipairs(all) do if e.name == 'Player' then saved = e end end
        end
        function on_update(dt)
            -- The sandbox has no collectgarbage(); create ordinary allocation pressure.
            for i = 1, 2000 do local t = scene:entities() end
            assert(saved.valid and saved.id == entity.id)
            saved:get_component('stats').health = 17
        end
    )");
    instance->on_update(0.1f);
    EXPECT_EQ(entity_.get_component<Stats>().health_, 17);
}

TEST_F(ReflectionLua, AccessDoesNotGrantStructuralOrScriptSourcePermissions) {
    struct Locked { int value_ = 42; };
    schema_.component<Locked>("game.locked", "locked").property("value", &Locked::value_, Script{});
    entity_.add_component<Locked>();
    entity_.add_component<scene::ScriptComponent>();
    load(R"(
        assert(entity:get_component('locked').value == 42)
        assert(not entity:has_component('script') and entity:get_component('script') == nil)
        local other = scene:create_entity('Other')
        for _, key in ipairs({'locked', 'transform', 'script', 'environment', 'unknown'}) do
            assert(not pcall(function() entity:remove_component(key) end))
            assert(not pcall(function() other:add_component(key) end))
        end
        local transform = entity:get_component('transform')
        transform.translation = {1, 2, 3}
        assert(entity:get_translation() == 1)
        local sprite = entity:add_sprite('123')
        assert(sprite.texture_asset_id == '123')
        assert(not pcall(function() sprite.texture_asset_id = '456' end))
        sprite.color = {0.5, 1, 0}
        assert(entity:get_component('sprite_renderer').color[4] == 1)
        local light = entity:add_component('light')
        light.type = 'point'
        light.range = 23
        assert(not pcall(function() light.shadow_map_size = 12 end))
    )");
    EXPECT_EQ(entity_.get_component<scene::LightComponent>().type_, scene::LightType::Point);
    EXPECT_FLOAT_EQ(entity_.get_component<scene::LightComponent>().range_, 23);
    EXPECT_EQ(entity_.get_component<scene::SpriteRendererComponent>().texture_asset_id_.value(), 123u);
}

} // namespace
