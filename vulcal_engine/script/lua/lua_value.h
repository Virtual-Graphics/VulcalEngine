#pragma once

#include "base/uuid.h"
#include "scene/entity.h"

#include <stdexcept>
#include <string>

namespace vulcal::script::lua {

base::UUID parse_uuid(const std::string& value);

template<typename T>
T& require_component(scene::Entity entity, const char* name) {
    if (!entity.valid()) throw std::runtime_error("entity is invalid");
    if (!entity.has_component<T>()) throw std::runtime_error(std::string("entity has no ") + name + " component");
    return entity.get_component<T>();
}

} // namespace vulcal::script::lua
