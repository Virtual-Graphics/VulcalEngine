#pragma once

#include "scene/entity.h"

#include <sol/forward.hpp>
#include <string_view>

namespace vulcal::reflect {
class Registry;
class TypeInfo;
class ValueRef;
}

namespace vulcal::script::lua {

// A proxy refers to a component slot, never to its address in an ECS pool.
// Resolve the current instance on every access, including accesses after yield.
struct BoundComponent {
    scene::Entity entity_;
    const reflect::Registry& types_;
    const reflect::TypeInfo& type_;
    reflect::ValueRef (*get_)(scene::Entity);

    sol::object read(std::string_view name, sol::this_state state) const;
    void write(std::string_view name, sol::stack_object value) const;
};

} // namespace vulcal::script::lua
