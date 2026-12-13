#pragma once

#include "reflection/registry.h"
#include "scene/component_snapshot.h"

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
    ComponentSnapshot::Ptr (*capture_)(reflect::ValueRef);
    ComponentSnapshot::Ptr (*draft_)(Entity, const Edit&);
    bool (*try_copy_)(entt::registry&, entt::entity, reflect::ValueRef);

    bool supports_snapshot() const { return capture_ != nullptr; }
    void require_snapshot() const {
        if (!supports_snapshot()) throw std::logic_error("Cannot snapshot scene component '" + key_ + "'");
    }
    ComponentSnapshot::Ptr capture(reflect::ValueRef source) const {
        require_snapshot();
        return capture_(source);
    }
    ComponentSnapshot::Ptr draft(Entity entity, const Edit& edit) const {
        require_snapshot();
        return draft_(entity, edit);
    }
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

    // Entity names are stored separately from the component map on disk.
    static const ComponentBinding& name_binding();

    template<typename T, typename Policy = DefaultSnapshot<T>>
    requires (std::default_initializable<T> && !std::is_empty_v<T> &&
              !std::same_as<T, IDComponent> && !std::same_as<T, TagComponent>)
    reflect::TypeBuilder<T> component(std::string id, std::string key) {
        check_key(key);
        auto type = registry_.type<T>(std::move(id));
        components_.push_back(make_binding<T, Policy>(std::move(key)));
        return type;
    }

private:
    template<typename T, typename Policy>
    static ComponentBinding make_binding(std::string key) {
        ComponentBinding binding{
            typeid(T), std::move(key), std::same_as<T, TransformComponent> || std::same_as<T, TagComponent>,
            [](const entt::registry& registry, entt::entity entity) -> std::optional<reflect::ValueRef> {
                if (const auto* value = registry.try_get<T>(entity)) return reflect::ValueRef{ *value };
                return std::nullopt;
            },
            [](Entity entity) -> reflect::ValueRef { return entity.get_component<T>(); },
            [](Entity entity) -> reflect::ValueRef {
                // create_entity already installs the required transform.
                if constexpr (std::same_as<T, TransformComponent> || std::same_as<T, TagComponent>) return entity.get_component<T>();
                else return entity.add_component<T>();
            },
            [](Entity entity) { entity.remove_component<T>(); },
            nullptr, nullptr,
            [](entt::registry& destination, entt::entity target, reflect::ValueRef source) {
                if constexpr (!std::is_void_v<Policy> && !std::same_as<Policy, CopySnapshot<T>>) {
                    destination.emplace<T>(target, Policy::restore(Policy::capture(source.get<T>())));
                } else if constexpr (std::is_copy_constructible_v<T>) {
                    destination.emplace<T>(target, source.get<T>());
                } else {
                    return false;
                }
                return true;
            }
        };
        if constexpr (!std::is_void_v<Policy>) {
            using Snapshot = detail::StoredComponent<T, Policy>;
            binding.capture_ = [](reflect::ValueRef value) -> ComponentSnapshot::Ptr {
                return std::make_shared<Snapshot>(value.get<T>());
            };
            binding.draft_ = [](Entity entity, const ComponentBinding::Edit& edit) -> ComponentSnapshot::Ptr {
                const auto& current = entity.get_component<T>();
                auto draft = [&] {
                    if constexpr (std::same_as<Policy, CopySnapshot<T>>) return T(current);
                    else return Policy::restore(Policy::capture(current));
                }();
                if (!edit(draft)) return {};
                if constexpr (std::equality_comparable<T>) {
                    if (current == draft) return {};
                }
                return std::make_shared<Snapshot>(draft);
            };
        }
        return binding;
    }

    void check_key(const std::string& key) const;

    reflect::Registry registry_;
    std::vector<ComponentBinding> components_;
};

} // namespace vulcal::scene
