#pragma once

#include "serialization/reflected_yaml.h"

#include <functional>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace editor {

// Stored with the registration, never in a workspace snapshot. The native
// object lives in the plugin, the descriptors in its final registration.
struct WorkspaceState {
    using Types = vulcal::reflect::Registry;
    std::function<YAML::Node(const Types&)> capture_;
    std::function<void(const Types&, const YAML::Node*)> restore_;

    template<typename T>
    static WorkspaceState bind(T& state, unsigned version) {
        static_assert(std::is_nothrow_move_assignable_v<T>, "Publishing a workspace draft must not throw");
        return {
            [&state, version](const Types& types) {
                YAML::Node snapshot;
                snapshot["version"] = version;
                snapshot["data"] = vulcal::serialization::write_yaml(types, state);
                return snapshot;
            },
            [&state, version, defaults = state](const Types& types, const YAML::Node* snapshot) {
                auto draft = defaults;
                if (snapshot) {
                    if ((*snapshot)["version"].as<unsigned>() != version) throw std::runtime_error("Incompatible state version");
                    vulcal::serialization::read_yaml(types, (*snapshot)["data"], draft);
                }
                state = std::move(draft);
            }
        };
    }
};

} // namespace editor
