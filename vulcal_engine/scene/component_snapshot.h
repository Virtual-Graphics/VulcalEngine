#pragma once

#include "scene/scene.h"

#include <concepts>
#include <memory>
#include <type_traits>

namespace vulcal::scene {

// An immutable component memento, not a reflected value. Only the schema
// knows its representation; callers can neither inspect nor borrow its data.
class ComponentSnapshot {
public:
    using Ptr = std::shared_ptr<const ComponentSnapshot>;
    virtual ~ComponentSnapshot() = default;
    virtual void restore(Entity target) const = 0;
    virtual bool matches(Entity target) const = 0;
};

// Use the default only when a copy owns all mutable state. Supply a policy
// with capture(const T&) -> State and restore(const State&) -> T otherwise.
template<typename T>
struct CopySnapshot {
    static T capture(const T& value) { return value; }
    static T restore(const T& state) { return state; }
};

template<typename T>
using DefaultSnapshot = std::conditional_t<std::is_copy_constructible_v<T> && std::is_move_assignable_v<T>,
                                           CopySnapshot<T>, void>;

namespace detail {

template<typename T, typename Policy>
class StoredComponent final : public ComponentSnapshot {
public:
    explicit StoredComponent(const T& value) : state_(Policy::capture(value)) {}

    void restore(Entity target) const override {
        // Materialize before touching the target, even for a custom policy.
        auto value = Policy::restore(state_);
        if (target.has_component<T>()) target.get_component<T>() = std::move(value);
        else target.add_component<T>(std::move(value));
    }

    bool matches(Entity target) const override {
        if constexpr (std::equality_comparable<State>) {
            const auto& value = target.get_component<T>();
            if constexpr (std::same_as<Policy, CopySnapshot<T>>) return value == state_;
            else return Policy::capture(value) == state_;
        }
        return false;
    }

private:
    using State = decltype(Policy::capture(std::declval<const T&>()));
    static_assert(std::is_object_v<State>, "Snapshot capture must return owned state");
    State state_;
};

} // namespace detail
} // namespace vulcal::scene
