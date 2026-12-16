#pragma once

#include <utility>

namespace vulcal::scene {

inline Entity::Entity(entt::entity handle, Scene& scene)
        : handle_(handle),
          scene_(&scene) {}

inline bool Entity::valid() const { return scene_ != nullptr && scene_->contains(*this); }

template<typename T>
bool Entity::has_component() const {
    return scene_ != nullptr && scene_->has_component<T>(*this);
}

template<typename T>
T& Entity::get_component() const {
    if (!scene_) throw std::invalid_argument("Entity has no scene");
    return scene_->get_component<T>(*this);
}

template<typename T, typename... Args>
T& Entity::add_component(Args&&... args) const {
    if (!scene_) throw std::invalid_argument("Entity has no scene");
    return scene_->add_component<T>(*this, std::forward<Args>(args)...);
}

template<typename T>
void Entity::remove_component() const {
    if (!scene_) throw std::invalid_argument("Entity has no scene");
    scene_->remove_component<T>(*this);
}

inline Entity Entity::parent() const {
    if (!scene_) throw std::invalid_argument("Entity has no scene");
    return scene_->parent_of(*this);
}

inline std::vector<Entity> Entity::children() const {
    if (!scene_) throw std::invalid_argument("Entity has no scene");
    return scene_->children_of(*this);
}

inline void Entity::set_parent(Entity new_parent, bool keep_world_transform) const {
    if (!scene_) throw std::invalid_argument("Entity has no scene");
    scene_->set_parent(*this, new_parent, keep_world_transform);
}

inline glm::mat4 Entity::world_transform() const {
    if (!scene_) throw std::invalid_argument("Entity has no scene");
    return scene_->world_transform(*this);
}

} // namespace vulcal::scene
