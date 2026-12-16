#include "scene/scene.h"

#include "base/logger.h"
#include "scene/scene_schema.h"

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/matrix_decompose.hpp>

#include <algorithm>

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

        glm::vec3 scale_out{ 1.0f };
        glm::quat orientation{ 1.0f, 0.0f, 0.0f, 0.0f };
        glm::vec3 translation_out{ 0.0f };
        glm::vec3 skew{ 0.0f };
        glm::vec4 perspective{ 0.0f };
        if (glm::decompose(local_matrix, scale_out, orientation, translation_out, skew, perspective)) {
            auto& transform        = registry_.get<TransformComponent>(child_handle);
            transform.translation_ = translation_out;
            transform.rotation_    = glm::normalize(orientation);
            transform.scale_       = scale_out;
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
