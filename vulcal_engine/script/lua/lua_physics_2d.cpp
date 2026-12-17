#include "script/lua/lua_physics_2d.h"

#include "physics/physics2d/physics_system_2d.h"
#include "scene/scene.h"
#include "script/lua/lua_entity.h"

#include <tuple>

namespace vulcal::script::lua {

void bind_physics_2d(sol::state& lua, const scene::SceneSchema& schema,
                     physics::PhysicsSystem2D* physics2d) {
    auto table = lua.create_named_table("Physics2D");

    table.set_function("set_gravity", [physics2d](float x, float y) {
        if (!physics2d) return;
        physics2d->set_gravity({ x, y });
    });

    table.set_function("get_gravity", [physics2d]() -> std::tuple<float, float> {
        if (!physics2d) return { 0.0f, 0.0f };
        const auto g = physics2d->gravity();
        return { g.x, g.y };
    });

    table.set_function("apply_force", [physics2d](const BoundEntity& target, float x, float y) {
        if (!physics2d || !target.valid()) return;
        physics2d->apply_force(target.native_entity(), { x, y });
    });

    table.set_function("apply_impulse", [physics2d](const BoundEntity& target, float x, float y) {
        if (!physics2d || !target.valid()) return;
        physics2d->apply_impulse(target.native_entity(), { x, y });
    });

    table.set_function("get_velocity", [physics2d](const BoundEntity& target) -> std::tuple<float, float> {
        if (!physics2d || !target.valid()) return { 0.0f, 0.0f };
        const auto v = physics2d->get_velocity(target.native_entity());
        return { v.x, v.y };
    });

    table.set_function("set_velocity", [physics2d](const BoundEntity& target, float x, float y) {
        if (!physics2d || !target.valid()) return;
        physics2d->set_velocity(target.native_entity(), { x, y });
    });

    table.set_function("body_count", [physics2d]() -> int {
        return physics2d ? physics2d->body_count() : 0;
    });

    table.set_function("raycast", [&schema, physics2d](
                                          float ox, float oy,
                                          float dx, float dy,
                                          float max_distance, sol::this_state state) -> sol::object {
        sol::state_view view(state);
        if (!physics2d) return sol::make_object(view, sol::lua_nil);

        const auto hit = physics2d->raycast({ ox, oy }, { dx, dy }, max_distance);
        if (!hit.hit) return sol::make_object(view, sol::lua_nil);

        sol::table result = view.create_table();
        if (hit.entity.valid()) {
            result["entity"] = BoundEntity{ hit.entity, schema };
        }
        sol::table point = view.create_table();
        point[1]         = hit.point.x;
        point[2]         = hit.point.y;
        result["point"]  = point;

        sol::table normal = view.create_table();
        normal[1]         = hit.normal.x;
        normal[2]         = hit.normal.y;
        result["normal"]  = normal;

        result["distance"] = hit.distance;
        result["fraction"] = hit.fraction;
        return result;
    });
}

} // namespace vulcal::script::lua
