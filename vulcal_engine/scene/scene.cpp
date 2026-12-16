#include "scene/scene.h"

#include "asset/res/prefab_asset.h"
#include "base/logger.h"
#include "base/math.h"
#include "scene/scene_schema.h"
#include "serialization/reflected_yaml.h"

#include <algorithm>
#include <unordered_map>
#include <yaml-cpp/yaml.h>

namespace vulcal::scene {
namespace {

template<typename T>
void copy_component(entt::registry& destination, entt::entity target, const entt::registry& source, entt::entity entity) {
    if (const auto* component = source.try_get<T>(entity)) {
        destination.emplace<T>(target, *component);
    }
}

void copy_components(entt::registry& destination, entt::entity target, const entt::registry& source, entt::entity entity,
                     const SceneSchema& schema) {
    for (const auto& binding: schema.components()) {
        const auto value = binding.find_(source, entity);
        if (value && !binding.try_copy_(destination, target, *value)) {
            throw std::logic_error("Cannot clone scene component '" + binding.key_ + "': type is not copy-constructible");
        }
    }
}

bool subtree_has_environment(const entt::registry& registry, entt::entity handle) {
    if (registry.all_of<EnvironmentComponent>(handle)) return true;
    if (const auto* hierarchy = registry.try_get<HierarchyComponent>(handle)) {
        for (const auto child: hierarchy->children_) {
            if (subtree_has_environment(registry, child)) return true;
        }
    }
    return false;
}

void destroy_subtree(entt::registry& registry, entt::entity handle) {
    if (!registry.valid(handle)) return;
    if (auto* hierarchy = registry.try_get<HierarchyComponent>(handle)) {
        const auto children = std::move(hierarchy->children_);
        for (const auto child: children) {
            destroy_subtree(registry, child);
        }
    }
    base::log::trace("[scene] Destroyed entity (handle {})", static_cast<std::uint32_t>(handle));
    registry.destroy(handle);
}

entt::entity clone_subtree(entt::registry& registry, entt::entity source, entt::entity parent, bool is_root,
                           const SceneSchema& schema) {
    auto name = registry.get<TagComponent>(source).name_;
    if (is_root) name += " Copy";

    const auto copy = registry.create();
    try {
        registry.emplace<IDComponent>(copy);
        registry.emplace<TagComponent>(copy, TagComponent{ std::move(name) });
        registry.emplace<HierarchyComponent>(copy, HierarchyComponent{ .parent_ = parent });
        copy_components(registry, copy, registry, source, schema);
        if (auto* camera = registry.try_get<CameraComponent>(copy)) camera->primary_ = false;
        if (parent != entt::null) {
            registry.get<HierarchyComponent>(parent).children_.push_back(copy);
        }

        if (const auto* source_hierarchy = registry.try_get<HierarchyComponent>(source)) {
            const auto source_children = source_hierarchy->children_;
            for (const auto child: source_children) {
                clone_subtree(registry, child, copy, false, schema);
            }
        }
    } catch (...) {
        if (parent != entt::null) {
            auto& siblings = registry.get<HierarchyComponent>(parent).children_;
            std::erase(siblings, copy);
        }
        destroy_subtree(registry, copy);
        throw;
    }
    return copy;
}

} // namespace

Scene::Scene(const Scene& other, const SceneSchema& schema) {
    const auto& entities = *other.registry_.storage<entt::entity>();

    for (auto [entity]: entities.each()) {
        const auto copy = registry_.create(entity);
        copy_component<IDComponent>(registry_, copy, other.registry_, entity);
        copy_component<TagComponent>(registry_, copy, other.registry_, entity);
        copy_component<HierarchyComponent>(registry_, copy, other.registry_, entity);
        copy_components(registry_, copy, other.registry_, entity, schema);
    }
}

Scene& Scene::operator=(const Scene& other) {
    if (this != &other) {
        Scene copy(other);
        registry_.swap(copy.registry_);
    }

    return *this;
}

Entity Scene::create_entity(const std::string& name) {
    const auto entity = registry_.create();
    registry_.emplace<IDComponent>(entity);
    registry_.emplace<TagComponent>(entity, TagComponent{ name });
    registry_.emplace<HierarchyComponent>(entity);
    registry_.emplace<TransformComponent>(entity);
    base::log::trace("[scene] Created entity '{}' (handle {})", name, static_cast<std::uint32_t>(entity));
    return Entity{ entity, *this };
}

Entity Scene::duplicate_entity(Entity source, const SceneSchema& schema) {
    require_entity(source);
    if (subtree_has_environment(registry_, source.handle())) {
        throw std::logic_error("Cannot duplicate an entity with an Environment component: only one Environment is supported per scene");
    }

    const auto parent = registry_.get<HierarchyComponent>(source.handle()).parent_;
    const auto copy   = clone_subtree(registry_, source.handle(), parent, true, schema);
    return Entity{ copy, *this };
}

std::vector<Entity> Scene::instantiate_prefab(const asset::PrefabData& prefab, Entity parent, const SceneSchema& schema) {
    if (parent) require_entity(parent);

    const auto root = YAML::Load(prefab.yaml_);
    if (!root.IsMap() || !root["format_version"] || root["format_version"].as<std::uint32_t>() != 1u) {
        throw std::runtime_error("Unsupported prefab format version");
    }
    const auto entities = root["entities"];
    if (!entities || !entities.IsSequence()) {
        throw std::runtime_error("Prefab is missing entities sequence");
    }

    std::unordered_map<std::uint64_t, Entity> by_template_id;
    std::vector<std::pair<Entity, std::uint64_t>> pending_parents;
    std::vector<Entity> created;
    std::vector<Entity> roots;

    try {
        for (const auto& node: entities) {
            const auto template_id = node["id"].as<std::uint64_t>();
            auto entity            = create_entity(node["name"].as<std::string>());
            created.push_back(entity);
            for (const auto& binding: schema.components()) {
                if (const auto data = node[binding.key_]) {
                    serialization::read_yaml(schema.registry(), data, binding.attach_(entity));
                } else if (binding.required_) {
                    throw std::runtime_error("Missing required prefab component '" + binding.key_ + "'");
                }
            }
            if (auto* camera = registry_.try_get<CameraComponent>(entity.handle())) {
                camera->primary_ = false;
            }
            by_template_id.emplace(template_id, entity);
            if (const auto parent_node = node["parent"]) {
                pending_parents.emplace_back(entity, parent_node.as<std::uint64_t>());
            } else {
                roots.push_back(entity);
            }
        }

        for (const auto& [child, template_parent_id]: pending_parents) {
            const auto it = by_template_id.find(template_parent_id);
            if (it == by_template_id.end()) {
                throw std::runtime_error("Prefab references unknown parent entity ID: " + std::to_string(template_parent_id));
            }
            set_parent(child, it->second, false);
        }

        if (parent) {
            for (const auto root_entity: roots) {
                set_parent(root_entity, parent, false);
            }
        }
    } catch (...) {
        for (const auto entity: created) {
            if (contains(entity)) destroy_entity(entity);
        }
        throw;
    }

    return roots;
}

bool Scene::contains(Entity entity) const { return entity.scene_ == this && registry_.valid(entity.handle_); }

void Scene::set_parent(Entity child, Entity new_parent, bool keep_world_transform) {
    require_entity(child);
    if (new_parent) require_entity(new_parent);

    const entt::entity child_handle  = child.handle();
    const entt::entity parent_handle = new_parent ? new_parent.handle() : entt::null;

    if (child_handle == parent_handle) {
        throw std::invalid_argument("Cannot set an entity as its own parent");
    }
    if (new_parent && is_ancestor_of(child, new_parent)) {
        throw std::invalid_argument("Cannot create a cycle in entity hierarchy");
    }

    auto& child_hierarchy = registry_.get<HierarchyComponent>(child_handle);
    if (child_hierarchy.parent_ == parent_handle) return;

    const glm::mat4 old_world = keep_world_transform ? world_transform(child_handle) : glm::mat4(1.0f);

    if (child_hierarchy.parent_ != entt::null && registry_.valid(child_hierarchy.parent_)) {
        auto& old_siblings = registry_.get<HierarchyComponent>(child_hierarchy.parent_).children_;
        std::erase(old_siblings, child_handle);
    }

    child_hierarchy.parent_ = parent_handle;
    if (parent_handle != entt::null) {
        registry_.get<HierarchyComponent>(parent_handle).children_.push_back(child_handle);
    }

    if (keep_world_transform) {
        const glm::mat4 parent_world = parent_handle != entt::null ? world_transform(parent_handle) : glm::mat4(1.0f);
        const glm::mat4 local_matrix = glm::inverse(parent_world) * old_world;

        if (const auto decomposed = base::math::decompose_trs(local_matrix)) {
            auto& transform        = registry_.get<TransformComponent>(child_handle);
            transform.translation_ = decomposed->translation_;
            transform.rotation_    = decomposed->rotation_;
            transform.scale_       = decomposed->scale_;
        }
    }
}

Entity Scene::parent_of(Entity entity) {
    require_entity(entity);
    const auto parent = registry_.get<HierarchyComponent>(entity.handle()).parent_;
    return parent != entt::null && registry_.valid(parent) ? Entity{ parent, *this } : Entity{};
}

std::vector<Entity> Scene::children_of(Entity entity) {
    require_entity(entity);
    const auto& children = registry_.get<HierarchyComponent>(entity.handle()).children_;
    std::vector<Entity> result;
    result.reserve(children.size());
    for (const auto handle: children) {
        if (registry_.valid(handle)) result.emplace_back(handle, *this);
    }
    return result;
}

std::vector<Entity> Scene::root_entities() {
    std::vector<Entity> roots;
    const auto view = registry_.view<const HierarchyComponent>();
    for (const auto handle: view) {
        if (view.get<const HierarchyComponent>(handle).parent_ == entt::null) {
            roots.emplace_back(handle, *this);
        }
    }
    return roots;
}

bool Scene::is_ancestor_of(Entity ancestor, Entity descendant) const {
    if (!contains(ancestor) || !contains(descendant)) return false;
    auto current = registry_.get<HierarchyComponent>(descendant.handle()).parent_;
    while (current != entt::null && registry_.valid(current)) {
        if (current == ancestor.handle()) return true;
        current = registry_.get<HierarchyComponent>(current).parent_;
    }
    return false;
}

glm::mat4 Scene::world_transform(Entity entity) const {
    require_entity(entity);
    return world_transform(entity.handle());
}

glm::mat4 Scene::world_transform(entt::entity handle) const {
    if (!registry_.valid(handle)) throw std::invalid_argument("Entity handle is invalid");
    glm::mat4 world = registry_.get<TransformComponent>(handle).matrix();
    auto parent     = registry_.get<HierarchyComponent>(handle).parent_;
    while (parent != entt::null && registry_.valid(parent)) {
        world  = registry_.get<TransformComponent>(parent).matrix() * world;
        parent = registry_.get<HierarchyComponent>(parent).parent_;
    }
    return world;
}

Entity Scene::find_by_id(const base::UUID& id) {
    const auto view = registry_.view<const IDComponent>();
    for (const auto handle: view) {
        if (view.get<const IDComponent>(handle).id_ == id) return Entity{ handle, *this };
    }
    return {};
}

void Scene::require_entity(Entity entity) const {
    if (!contains(entity)) {
        base::log::error("[scene] Entity is invalid or belongs to another scene");
        throw std::invalid_argument("Entity is invalid or belongs to another scene");
    }
}

void Scene::destroy_entity(Entity entity) {
    require_entity(entity);
    const auto handle = entity.handle();
    if (const auto parent = registry_.get<HierarchyComponent>(handle).parent_;
        parent != entt::null && registry_.valid(parent)) {
        auto& siblings = registry_.get<HierarchyComponent>(parent).children_;
        std::erase(siblings, handle);
    }
    destroy_subtree(registry_, handle);
}

} // namespace vulcal::scene
