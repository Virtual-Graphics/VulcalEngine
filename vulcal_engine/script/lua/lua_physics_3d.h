#pragma once

#include <sol/sol.hpp>

namespace vulcal::physics {
class PhysicsSystem3D;
}
namespace vulcal::scene {
class SceneSchema;
}

namespace vulcal::script::lua {

void bind_physics_3d(sol::state& lua, const scene::SceneSchema& schema,
                     physics::PhysicsSystem3D* physics3d);

} // namespace vulcal::script::lua
