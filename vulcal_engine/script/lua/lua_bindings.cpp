#include "script/lua/lua_bindings.h"

#include "asset/asset_manager.h"
#include "asset/asset_registry.h"
#include "asset/res/prefab_asset.h"
#include "audio/audio_system.h"
#include "base/logger.h"
#include "engine/game_state.h"
#include "physics/physics2d/physics_system_2d.h"
#include "physics/physics3d/physics_system_3d.h"
#include "resource/resource_provider.h"
#include "scene/scene.h"
#include "script/lua/lua_audio.h"
#include "script/lua/lua_components.h"
#include "script/lua/lua_debug.h"
#include "script/lua/lua_entity.h"
#include "script/lua/lua_input.h"
#include "script/lua/lua_log.h"
#include "script/lua/lua_physics_2d.h"
#include "script/lua/lua_physics_3d.h"
#include "script/lua/lua_scene.h"

namespace vulcal::script::lua {

void bind_all(LuaBindingContext& context) {
    auto& lua = context.lua;
    lua.new_usertype<BoundComponent>("Component", sol::no_constructor,
        sol::meta_function::index, &BoundComponent::read,
        sol::meta_function::new_index, &BoundComponent::write);

    auto entity = lua.new_usertype<BoundEntity>("Entity", sol::no_constructor,
        "name", sol::readonly_property(&BoundEntity::name),
        "id", sol::readonly_property(&BoundEntity::id),
        "valid", sol::readonly_property(&BoundEntity::valid),
        "destroy", &BoundEntity::destroy,
        "get_component", &BoundEntity::get_component,
        "has_component", &BoundEntity::has_component,
        "add_component", &BoundEntity::add_component,
        "remove_component", &BoundEntity::remove_component,
        "get_translation", &BoundEntity::get_translation,
        "set_translation", &BoundEntity::set_translation,
        "get_rotation", &BoundEntity::get_rotation,
        "set_rotation", &BoundEntity::set_rotation,
        "get_scale", &BoundEntity::get_scale,
        "set_scale", &BoundEntity::set_scale,
        "get_parent", &BoundEntity::get_parent,
        "set_parent", sol::overload(
            [](BoundEntity& self, std::optional<BoundEntity> parent) { self.set_parent(std::move(parent), true); },
            &BoundEntity::set_parent),
        "children", [](const BoundEntity& self, sol::this_state state) {
            const auto list = self.children();
            auto result = sol::state_view(state).create_table(static_cast<int>(list.size()), 0);
            int i = 1;
            for (const auto& child: list) result.raw_set(i++, BoundEntity{ child });
            return result;
        });

    // Shortcuts use the same proxies and permissions as explicit key lookup.
    const auto shortcut = [&](const char* name, const char* key) {
        entity[name] = sol::readonly_property([key](const BoundEntity& self) { return self.get_component(key); });
    };
    shortcut("sprite", "sprite_renderer");
    shortcut("mesh", "mesh_renderer");
    shortcut("light", "light");
    shortcut("camera", "camera");
    shortcut("environment", "environment");
    shortcut("audio_source", "audio_source");
    shortcut("audio_listener", "audio_listener");
    shortcut("rigidbody3d", "rigidbody3d");
    shortcut("collider3d", "collider3d");
    shortcut("rigidbody2d", "rigidbody2d");
    shortcut("collider2d", "collider2d");
    shortcut("ui_canvas", "ui_canvas");
    shortcut("rect_transform", "rect_transform");
    shortcut("ui_image", "ui_image");
    shortcut("ui_text", "ui_text");
    shortcut("world_text", "world_text");
    entity.set_function("add_sprite", sol::overload(
        [](BoundEntity& self) { return self.add_sprite({}); }, &BoundEntity::add_sprite));
    entity.set_function("add_mesh", &BoundEntity::add_mesh);
    entity.set_function("add_audio_source", sol::overload(
        [](BoundEntity& self) { return self.add_audio_source({}); }, &BoundEntity::add_audio_source));
    entity.set_function("add_audio_listener", [](BoundEntity& self) { return self.add_component("audio_listener"); });
    entity.set_function("add_rigidbody3d", [](BoundEntity& self) { return self.add_component("rigidbody3d"); });
    entity.set_function("add_collider3d", [](BoundEntity& self) { return self.add_component("collider3d"); });
    entity.set_function("add_rigidbody2d", [](BoundEntity& self) { return self.add_component("rigidbody2d"); });
    entity.set_function("add_collider2d", [](BoundEntity& self) { return self.add_component("collider2d"); });
    entity.set_function("add_camera", [](BoundEntity& self) { return self.add_component("camera"); });
    entity.set_function("add_light", [](BoundEntity& self) { return self.add_component("light"); });
    entity.set_function("add_ui_canvas", [](BoundEntity& self) { return self.add_component("ui_canvas"); });
    entity.set_function("add_rect_transform", [](BoundEntity& self) { return self.add_component("rect_transform"); });
    entity.set_function("add_ui_image", [](BoundEntity& self) { return self.add_component("ui_image"); });
    entity.set_function("add_ui_text", [](BoundEntity& self) { return self.add_component("ui_text"); });
    entity.set_function("add_world_text", [](BoundEntity& self) { return self.add_component("world_text"); });
    entity.set_function("remove_camera", [](BoundEntity& self) { return self.remove_component("camera"); });
    entity.set_function("remove_light", [](BoundEntity& self) { return self.remove_component("light"); });
    entity.set_function("remove_ui_canvas", [](BoundEntity& self) { return self.remove_component("ui_canvas"); });
    entity.set_function("remove_rect_transform", [](BoundEntity& self) { return self.remove_component("rect_transform"); });
    entity.set_function("remove_ui_image", [](BoundEntity& self) { return self.remove_component("ui_image"); });
    entity.set_function("remove_ui_text", [](BoundEntity& self) { return self.remove_component("ui_text"); });
    entity.set_function("remove_world_text", [](BoundEntity& self) { return self.remove_component("world_text"); });
    entity.set_function("remove_sprite", [](BoundEntity& self) { return self.remove_component("sprite_renderer"); });
    entity.set_function("remove_mesh", [](BoundEntity& self) { return self.remove_component("mesh_renderer"); });
    entity.set_function("remove_audio_source", [](BoundEntity& self) { return self.remove_component("audio_source"); });
    entity.set_function("remove_audio_listener", [](BoundEntity& self) { return self.remove_component("audio_listener"); });
    entity.set_function("remove_rigidbody3d", [](BoundEntity& self) { return self.remove_component("rigidbody3d"); });
    entity.set_function("remove_collider3d", [](BoundEntity& self) { return self.remove_component("collider3d"); });
    entity.set_function("remove_rigidbody2d", [](BoundEntity& self) { return self.remove_component("rigidbody2d"); });
    entity.set_function("remove_collider2d", [](BoundEntity& self) { return self.remove_component("collider2d"); });
    entity.set_function("apply_force", [physics3d = context.physics3d](const BoundEntity& self, float x, float y, float z) {
        if (!physics3d || !self.valid()) return;
        physics3d->apply_force(self.native_entity(), { x, y, z });
    });
    entity.set_function("apply_impulse", [physics3d = context.physics3d](const BoundEntity& self, float x, float y, float z) {
        if (!physics3d || !self.valid()) return;
        physics3d->apply_impulse(self.native_entity(), { x, y, z });
    });
    entity.set_function("get_velocity", [physics3d = context.physics3d](const BoundEntity& self) -> std::tuple<float, float, float> {
        if (!physics3d || !self.valid()) return { 0.0f, 0.0f, 0.0f };
        const auto v = physics3d->get_velocity(self.native_entity());
        return { v.x, v.y, v.z };
    });
    entity.set_function("set_velocity", [physics3d = context.physics3d](const BoundEntity& self, float x, float y, float z) {
        if (!physics3d || !self.valid()) return;
        physics3d->set_velocity(self.native_entity(), { x, y, z });
    });
    entity.set_function("apply_force_2d", [physics2d = context.physics2d](const BoundEntity& self, float x, float y) {
        if (!physics2d || !self.valid()) return;
        physics2d->apply_force(self.native_entity(), { x, y });
    });
    entity.set_function("apply_impulse_2d", [physics2d = context.physics2d](const BoundEntity& self, float x, float y) {
        if (!physics2d || !self.valid()) return;
        physics2d->apply_impulse(self.native_entity(), { x, y });
    });
    entity.set_function("get_velocity_2d", [physics2d = context.physics2d](const BoundEntity& self) -> std::tuple<float, float> {
        if (!physics2d || !self.valid()) return { 0.0f, 0.0f };
        const auto v = physics2d->get_velocity(self.native_entity());
        return { v.x, v.y };
    });
    entity.set_function("set_velocity_2d", [physics2d = context.physics2d](const BoundEntity& self, float x, float y) {
        if (!physics2d || !self.valid()) return;
        physics2d->set_velocity(self.native_entity(), { x, y });
    });
    entity.set_function("play_audio", [&scene = context.scene, audio = context.audio](const BoundEntity& self) -> bool {
        if (!audio || !self.valid()) return false;
        return audio->play_entity(scene, self.native_entity()) != audio::kInvalidVoiceID;
    });
    entity.set_function("stop_audio", [audio = context.audio](const BoundEntity& self) {
        if (!audio || !self.valid()) return;
        audio->stop_entity(self.native_entity());
    });
    entity.set_function("is_audio_playing", [audio = context.audio](const BoundEntity& self) -> bool {
        if (!audio || !self.valid()) return false;
        return audio->is_entity_playing(self.native_entity());
    });

    auto spawn_prefab_impl = [&native_scene = context.scene, &schema = context.schema, services = context.services](
                                 const BoundScene&, sol::object path_or_id, std::optional<BoundEntity> parent,
                                 sol::this_state state) -> sol::table {
        sol::state_view view(state);
        auto result = view.create_table();
        std::shared_ptr<const asset::PrefabData> prefab;

        if (path_or_id.is<std::string>()) {
            const std::string path = path_or_id.as<std::string>();
            if (services.asset_registry && services.assets) {
                if (const auto id = services.asset_registry->find_id<asset::PrefabAssetTag>(path)) {
                    prefab = services.assets->load_prefab(*id);
                }
            }
            if (!prefab && services.resources && services.resources->contains(path)) {
                try {
                    const auto bytes = services.resources->read_binary(path);
                    prefab = std::make_shared<asset::PrefabData>(asset::PrefabAsset::read(bytes));
                } catch (const std::exception& error) {
                    base::log::error("[script] spawn_prefab failed reading '{}': {}", path, error.what());
                    return result;
                }
            }
            if (!prefab) {
                base::log::error("[script] spawn_prefab could not resolve prefab '{}'", path);
                return result;
            }
        } else if (path_or_id.is<std::uint64_t>() && services.assets) {
            const asset::PrefabAssetID id{ path_or_id.as<std::uint64_t>() };
            prefab = services.assets->load_prefab(id);
            if (!prefab) {
                base::log::error("[script] spawn_prefab could not load prefab ID {}", id.to_string());
                return result;
            }
        } else {
            base::log::error("[script] spawn_prefab expects a prefab path (string) or asset ID (integer)");
            return result;
        }

        scene::Entity parent_entity{};
        if (parent && parent->valid()) {
            parent_entity = parent->native_entity();
        }
        const auto roots = native_scene.instantiate_prefab(*prefab, parent_entity, schema);
        int idx = 1;
        for (const auto& root : roots) {
            result.raw_set(idx++, BoundEntity{ root, schema });
        }
        return result;
    };

    lua.new_usertype<BoundScene>("Scene", sol::no_constructor,
        "find", &BoundScene::find,
        "find_by_id", &BoundScene::find_by_id,
        "create_entity", &BoundScene::create_entity,
        "destroy", &BoundScene::destroy,
        "load", [req = context.services.request_scene_load](const BoundScene&, const std::string& path) {
            if (req) req(path);
            else base::log::warn("[script] scene:load('{}') ignored: no scene loader bound", path);
        },
        "reload", [req = context.services.request_scene_reload](const BoundScene&) {
            if (req) req();
            else base::log::warn("[script] scene:reload() ignored: no scene loader bound");
        },
        "spawn_prefab", sol::overload(
            [spawn_prefab_impl](const BoundScene& self, sol::object path_or_id, sol::this_state state) {
                return spawn_prefab_impl(self, std::move(path_or_id), std::nullopt, state);
            },
            spawn_prefab_impl),
        // Iterating a sol2 vector exposes references into that vector. A Lua
        // script can keep an entity long after the temporary vector is GC'd.
        "entities", [](const BoundScene& scene, sol::this_state state) {
            const auto entities = scene.entities();
            auto result = sol::state_view(state).create_table(static_cast<int>(entities.size()), 0);
            int i = 1;
            for (const auto& entity: entities) result.raw_set(i++, BoundEntity{ entity });
            return result;
        },
        "environment", sol::readonly_property(&BoundScene::environment));

    auto game_state_tbl = lua.create_named_table("GameState");
    game_state_tbl.set_function("set", [gs = context.services.game_state](const std::string& key, sol::object value) {
        if (!gs) return;
        if (value.is<bool>()) {
            gs->set(key, value.as<bool>());
        } else if (value.is<double>()) {
            gs->set(key, value.as<double>());
        } else if (value.is<std::string>()) {
            gs->set(key, value.as<std::string>());
        } else if (value.get_type() == sol::type::lua_nil || value.get_type() == sol::type::none) {
            gs->erase(key);
        }
    });
    game_state_tbl.set_function("get", [gs = context.services.game_state](const std::string& key, sol::variadic_args va, sol::this_state state) -> sol::object {
        sol::state_view view(state);
        if (gs) {
            if (const auto val = gs->get(key)) {
                return std::visit([&](const auto& v) { return sol::make_object(view, v); }, *val);
            }
        }
        if (va.size() > 0) return va[0];
        return sol::lua_nil;
    });
    game_state_tbl.set_function("has", [gs = context.services.game_state](const std::string& key) -> bool {
        return gs ? gs->has(key) : false;
    });
    game_state_tbl.set_function("erase", [gs = context.services.game_state](const std::string& key) -> bool {
        return gs ? gs->erase(key) : false;
    });
    game_state_tbl.set_function("clear", [gs = context.services.game_state]() {
        if (gs) gs->clear();
    });

    lua.new_usertype<BoundTime>("Time", sol::no_constructor,
        "delta", sol::readonly_property(&BoundTime::delta),
        "elapsed", sol::readonly_property(&BoundTime::elapsed),
        "frame", sol::readonly_property(&BoundTime::frame));

    lua["entity"] = BoundEntity{ context.entity, context.schema };
    lua["scene"]  = BoundScene{ context.scene, context.schema };
    lua["Time"]   = BoundTime{ context.time };

    bind_input(lua);
    bind_log(lua);
    bind_debug(lua);
    bind_audio(lua, context.scene, context.audio);
    bind_physics_2d(lua, context.schema, context.physics2d);
    bind_physics_3d(lua, context.schema, context.physics3d);
}

} // namespace vulcal::script::lua
