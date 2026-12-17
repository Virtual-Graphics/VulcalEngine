#pragma once

#include <sol/sol.hpp>

namespace vulcal::physics {
class PhysicsSystem2D;
}
namespace vulcal::scene {
class SceneSchema;
}

namespace vulcal::script::lua {

void bind_physics_2d(sol::state& lua, const scene::SceneSchema& schema,
                     physics::PhysicsSystem2D* physics2d);

} // namespace vulcal::script::lua
