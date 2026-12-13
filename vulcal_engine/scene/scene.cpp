#include "scene/scene.h"

#include "base/logger.h"
#include "scene/scene_schema.h"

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

} // namespace

Scene::Scene(const Scene& other, const SceneSchema& schema) {
    const auto& entities = *other.registry_.storage<entt::entity>();

    for (auto [entity]: entities.each()) {
        const auto copy = registry_.create(entity);
        copy_component<IDComponent>(registry_, copy, other.registry_, entity);
        copy_component<TagComponent>(registry_, copy, other.registry_, entity);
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
    registry_.emplace<TransformComponent>(entity);
    base::log::trace("[scene] Created entity '{}' (handle {})", name, static_cast<std::uint32_t>(entity));
    return Entity{ entity, *this };
}

Entity Scene::duplicate_entity(Entity source, const SceneSchema& schema) {
    require_entity(source);
    if (source.has_component<EnvironmentComponent>()) {
        throw std::logic_error("Cannot duplicate an entity with an Environment component: only one Environment is supported per scene");
    }

    auto name = source.get_component<TagComponent>().name_ + " Copy";
    const auto copy = registry_.create();
    try {
        registry_.emplace<IDComponent>(copy);
        registry_.emplace<TagComponent>(copy, TagComponent{ std::move(name) });
        copy_components(registry_, copy, registry_, source.handle(), schema);
        if (auto* camera = registry_.try_get<CameraComponent>(copy)) camera->primary_ = false;
    } catch (...) {
        registry_.destroy(copy);
        throw;
    }
    return Entity{ copy, *this };
}

bool Scene::contains(Entity entity) const { return entity.scene_ == this && registry_.valid(entity.handle_); }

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
    base::log::trace("[scene] Destroyed entity (handle {})", static_cast<std::uint32_t>(entity.handle_));
    registry_.destroy(entity.handle());
}

} // namespace vulcal::scene
