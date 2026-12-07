#include "script/lua/lua_debug.h"

#include "render/debug_draw.h"

namespace vulcal::script::lua {

void bind_debug(sol::state& lua) {
    auto debug = lua.create_table();

    debug["draw_line"] = [](float x1, float y1, float z1,
                            float x2, float y2, float z2,
                            sol::optional<float> r, sol::optional<float> g, sol::optional<float> b,
                            sol::optional<float> a, sol::optional<bool> depth_tested) {
        vulchovy::render::DebugDraw::draw_line(
            { x1, y1, z1 },
            { x2, y2, z2 },
            { r.value_or(1.0f), g.value_or(1.0f), b.value_or(1.0f), a.value_or(1.0f) },
            depth_tested.value_or(true));
    };

    debug["draw_ray"] = [](float ox, float oy, float oz,
                           float dx, float dy, float dz,
                           sol::optional<float> r, sol::optional<float> g, sol::optional<float> b,
                           sol::optional<float> a, sol::optional<bool> depth_tested) {
        vulchovy::render::DebugDraw::draw_ray(
            { ox, oy, oz },
            { dx, dy, dz },
            { r.value_or(1.0f), g.value_or(1.0f), b.value_or(1.0f), a.value_or(1.0f) },
            depth_tested.value_or(true));
    };

    debug["draw_box"] = [](float cx, float cy, float cz,
                           float sx, float sy, float sz,
                           sol::optional<float> r, sol::optional<float> g, sol::optional<float> b,
                           sol::optional<float> a, sol::optional<bool> depth_tested) {
        vulchovy::render::DebugDraw::draw_box(
            { cx, cy, cz },
            { sx, sy, sz },
            { r.value_or(1.0f), g.value_or(1.0f), b.value_or(1.0f), a.value_or(1.0f) },
            depth_tested.value_or(true));
    };

    debug["draw_axes"] = [](float cx, float cy, float cz,
                            sol::optional<float> size, sol::optional<bool> depth_tested) {
        vulchovy::render::DebugDraw::draw_axes(
            { cx, cy, cz },
            size.value_or(1.0f),
            depth_tested.value_or(true));
    };

    lua["Debug"] = debug;
}

} // namespace vulcal::script::lua
