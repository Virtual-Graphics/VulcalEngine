#pragma once

#include "script/lua/lua_entity.h"

#include <optional>
#include <string>
#include <vector>

namespace vulcal::scene {
class Scene;
}

namespace vulcal::script::lua {

class BoundScene {
public:
    BoundScene(scene::Scene& scene, const scene::SceneSchema& schema);

    std::optional<BoundEntity> find(const std::string& name) const;
    std::optional<BoundEntity> find_by_id(const std::string& id) const;
    BoundEntity create_entity(const std::string& name);
    void destroy(BoundEntity entity) const;
    std::vector<BoundEntity> entities() const;
    std::optional<BoundComponent> environment() const;

private:
    scene::Scene& scene_;
    const scene::SceneSchema& schema_;
};

} // namespace vulcal::script::lua
