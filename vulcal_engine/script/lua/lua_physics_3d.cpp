#include "script/lua/lua_physics_3d.h"

#include "physics/physics3d/physics_system_3d.h"
#include "scene/scene.h"
#include "script/lua/lua_entity.h"

#include <tuple>

namespace vulcal::script::lua {

void bind_physics_3d(sol::state& lua, const scene::SceneSchema& schema,
                     physics::PhysicsSystem3D* physics3d) {
    auto table = lua.create_named_table("Physics3D");

    table.set_function("set_gravity", [physics3d](float x, float y, float z) {
        if (!physics3d) return;
        physics3d->set_gravity({ x, y, z });
    });

    table.set_function("get_gravity", [physics3d]() -> std::tuple<float, float, float> {
        if (!physics3d) return { 0.0f, 0.0f, 0.0f };
        const auto g = physics3d->gravity();
        return { g.x, g.y, g.z };
    });

    table.set_function("apply_force", [physics3d](const BoundEntity& target, float x, float y, float z) {
        if (!physics3d || !target.valid()) return;
        physics3d->apply_force(target.native_entity(), { x, y, z });
    });

    table.set_function("apply_impulse", [physics3d](const BoundEntity& target, float x, float y, float z) {
        if (!physics3d || !target.valid()) return;
        physics3d->apply_impulse(target.native_entity(), { x, y, z });
    });

    table.set_function("get_velocity", [physics3d](const BoundEntity& target) -> std::tuple<float, float, float> {
        if (!physics3d || !target.valid()) return { 0.0f, 0.0f, 0.0f };
        const auto v = physics3d->get_velocity(target.native_entity());
        return { v.x, v.y, v.z };
    });

    table.set_function("set_velocity", [physics3d](const BoundEntity& target, float x, float y, float z) {
        if (!physics3d || !target.valid()) return;
        physics3d->set_velocity(target.native_entity(), { x, y, z });
    });

    table.set_function("body_count", [physics3d]() -> int {
        return physics3d ? physics3d->body_count() : 0;
    });

    table.set_function("raycast", [&schema, physics3d](
                                          float ox, float oy, float oz,
                                          float dx, float dy, float dz,
                                          float max_distance, sol::this_state state) -> sol::object {
        sol::state_view view(state);
        if (!physics3d) return sol::make_object(view, sol::lua_nil);

        const auto hit = physics3d->raycast({ ox, oy, oz }, { dx, dy, dz }, max_distance);
        if (!hit.hit) return sol::make_object(view, sol::lua_nil);

        sol::table result = view.create_table();
        if (hit.entity.valid()) {
            result["entity"] = BoundEntity{ hit.entity, schema };
        }
        sol::table point  = view.create_table();
        point[1]          = hit.point.x;
        point[2]          = hit.point.y;
        point[3]          = hit.point.z;
        result["point"]   = point;

        sol::table normal = view.create_table();
        normal[1]         = hit.normal.x;
        normal[2]         = hit.normal.y;
        normal[3]         = hit.normal.z;
        result["normal"]  = normal;

        result["distance"] = hit.distance;
        result["fraction"] = hit.fraction;
        return result;
    });
}

} // namespace vulcal::script::lua
