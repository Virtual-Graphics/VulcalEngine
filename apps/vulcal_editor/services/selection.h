#pragma once

#include "scene/scene.h"

namespace editor {

// Always check the active scene before dereferencing a potentially stale handle.
class Selection {
public:
    vulcal::scene::Entity get(const vulcal::scene::Scene* scene) const {
        return scene && scene->contains(selected_) ? selected_ : vulcal::scene::Entity{};
    }

    void set(const vulcal::scene::Scene* scene, vulcal::scene::Entity entity) {
        if (entity != vulcal::scene::Entity{} && (!scene || !scene->contains(entity))) {
            throw std::invalid_argument("Entity does not belong to the active scene");
        }
        selected_ = entity;
    }

    void clear() noexcept { selected_ = {}; }

    void rebind(const vulcal::scene::Scene& from, vulcal::scene::Scene& to) {
        const auto entity = get(&from);
        selected_ = entity ? to.find_by_id(entity.get_component<vulcal::scene::IDComponent>().id_) : vulcal::scene::Entity{};
    }

private:
    vulcal::scene::Entity selected_;
};

} // namespace editor
