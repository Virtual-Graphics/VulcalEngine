#pragma once

#include "reflection/value_ref.h"

#include <yaml-cpp/yaml.h>

namespace vulcal::reflect {
class Registry;
}

namespace vulcal::serialization {

YAML::Node write_yaml(const reflect::Registry& types, reflect::ValueRef object);

// Decode in place. Use a fresh object when a failed read must not affect live state.
void read_yaml(const reflect::Registry& types, const YAML::Node& node, reflect::ValueRef object);

} // namespace vulcal::serialization
