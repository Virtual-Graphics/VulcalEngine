#pragma once

#include "scene/entity.h"
#include "script/lua/lua_time.h"
#include "script/runtime_services.h"

#include <sol/sol.hpp>

namespace vulcal::audio {
class AudioSystem;
}
namespace vulcal::physics {
class PhysicsSystem2D;
class PhysicsSystem3D;
}
namespace vulcal::scene {
class Scene;
class SceneSchema;
}

namespace vulcal::script::lua {

struct LuaBindingContext {
    sol::state& lua;
    scene::Scene& scene;
    scene::Entity entity;
    const scene::SceneSchema& schema;
    TimeState& time;
    audio::AudioSystem* audio           = nullptr;
    physics::PhysicsSystem2D* physics2d = nullptr;
    physics::PhysicsSystem3D* physics3d = nullptr;
    RuntimeServices services;
};

void bind_all(LuaBindingContext& context);

} // namespace vulcal::script::lua
