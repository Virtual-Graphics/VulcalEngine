#pragma once

#include "reflection/registry.h"
#include "scene/scene.h"

#include <concepts>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <typeindex>
#include <utility>
#include <vector>

namespace vulcal::scene {

// A scene key and its ECS operations. The reflected fields live in Registry;
// neither the reflection core nor this binding knows about YAML.
struct ComponentBinding {
    using Edit = std::function<bool(reflect::ValueRef)>;

    std::type_index type_;
    std::string key_;
    bool required_;
    std::optional<reflect::ValueRef> (*find_)(const entt::registry&, entt::entity);
    reflect::ValueRef (*get_)(Entity);
    reflect::ValueRef (*attach_)(Entity);
    void (*remove_)(Entity);
    bool (*edit_)(Entity, const Edit&);
    bool (*try_copy_)(entt::registry&, entt::entity, reflect::ValueRef);
};

class SceneSchema {
public:
    // Every schema includes the built-in components. Projects can extend their own copy.
    SceneSchema();

    reflect::Registry& registry() { return registry_; }
    const reflect::Registry& registry() const { return registry_; }
    std::span<const ComponentBinding> components() const { return components_; }
    const ComponentBinding& binding(std::type_index type) const;
    const ComponentBinding* find_binding(std::string_view key) const;

    template<typename T>
    requires (std::default_initializable<T> && !std::is_empty_v<T> &&
              !std::same_as<T, IDComponent> && !std::same_as<T, TagComponent>)
    reflect::TypeBuilder<T> component(std::string id, std::string key) {
        check_key(key);
        auto type = registry_.type<T>(std::move(id));
        components_.push_back({
            typeid(T), std::move(key), std::same_as<T, TransformComponent>,
            [](const entt::registry& registry, entt::entity entity) -> std::optional<reflect::ValueRef> {
                if (const auto* value = registry.try_get<T>(entity)) return reflect::ValueRef{ *value };
                return std::nullopt;
            },
            [](Entity entity) -> reflect::ValueRef { return entity.get_component<T>(); },
            [](Entity entity) -> reflect::ValueRef {
                // create_entity already installs the required transform.
                if constexpr (std::same_as<T, TransformComponent>) return entity.get_component<T>();
                else return entity.add_component<T>();
            },
            [](Entity entity) { entity.remove_component<T>(); },
            [](Entity entity, const ComponentBinding::Edit& edit) {
                auto& current = entity.get_component<T>();
                if constexpr (std::is_copy_constructible_v<T> && std::is_move_assignable_v<T>) {
                    auto draft = current;
                    if (!edit(draft)) return false;
                    if constexpr (std::equality_comparable<T>) {
                        if (current == draft) return false;
                    }
                    current = std::move(draft);
                    return true;
                } else {
                    // Move-only components cannot be copied into an editing draft.
                    return edit(current);
                }
            },
            [](entt::registry& destination, entt::entity target, reflect::ValueRef source) {
                if constexpr (std::is_copy_constructible_v<T>) {
                    destination.emplace<T>(target, source.get<T>());
                    return true;
                } else {
                    return false;
                }
            }
        });
        return type;
    }

private:
    void check_key(const std::string& key) const;

    reflect::Registry registry_;
    std::vector<ComponentBinding> components_;
};

} // namespace vulcal::scene
