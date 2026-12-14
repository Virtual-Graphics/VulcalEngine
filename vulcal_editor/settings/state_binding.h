#pragma once

#include "serialization/reflected_yaml.h"

#include <functional>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace editor {

// Stored with the registration, never in a persisted snapshot. The native
// object lives in the plugin, the descriptors in its final registration.
struct StateBinding {
    using Types = vulcal::reflect::Registry;
    std::function<YAML::Node(const Types&)> capture_;
    std::function<void(const Types&, const YAML::Node*)> restore_;

    template<typename T>
    static StateBinding bind(T& state, unsigned version,
                             std::type_identity_t<std::function<void(const T&)>> validate = {}) {
        static_assert(std::is_nothrow_move_assignable_v<T>, "Publishing a state draft must not throw");
        if (validate) validate(state);
        return {
            [&state, version](const Types& types) {
                YAML::Node snapshot;
                snapshot["version"] = version;
                snapshot["data"] = vulcal::serialization::write_yaml(types, state);
                return snapshot;
            },
            [&state, version, defaults = state, validate = std::move(validate)](const Types& types, const YAML::Node* snapshot) {
                auto draft = defaults;
                if (snapshot) {
                    if ((*snapshot)["version"].as<unsigned>() != version) throw std::runtime_error("Incompatible state version");
                    vulcal::serialization::read_yaml(types, (*snapshot)["data"], draft);
                }
                if (validate) validate(draft);
                state = std::move(draft);
            }
        };
    }
};

} // namespace editor
