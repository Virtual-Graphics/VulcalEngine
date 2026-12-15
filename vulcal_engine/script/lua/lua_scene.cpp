#include "script/lua/lua_scene.h"

#include "scene/components.h"
#include "scene/scene.h"
#include "script/lua/lua_value.h"

namespace vulcal::script::lua {

BoundScene::BoundScene(scene::Scene& scene, const scene::SceneSchema& schema)
        : scene_(scene), schema_(schema) {}

std::optional<BoundEntity> BoundScene::find(const std::string& name) const {
    const auto view = scene_.registry().view<const scene::TagComponent>();
    for (const auto handle: view) {
        if (view.get<const scene::TagComponent>(handle).name_ == name) {
            return BoundEntity{ scene::Entity{ handle, scene_ }, schema_ };
        }
    }
    return std::nullopt;
}

std::optional<BoundEntity> BoundScene::find_by_id(const std::string& id) const {
    const auto expected = parse_uuid(id);
    const auto entity   = scene_.find_by_id(expected);
    if (!entity) return std::nullopt;
    return BoundEntity{ entity, schema_ };
}

BoundEntity BoundScene::create_entity(const std::string& name) { return BoundEntity{ scene_.create_entity(name), schema_ }; }

void BoundScene::destroy(BoundEntity entity) const { entity.destroy(); }

std::vector<BoundEntity> BoundScene::entities() const {
    std::vector<BoundEntity> result;
    const auto view = scene_.registry().view<const scene::IDComponent>();
    result.reserve(view.size());
    for (const auto handle: view) {
        result.emplace_back(scene::Entity{ handle, scene_ }, schema_);
    }
    return result;
}

std::optional<BoundComponent> BoundScene::environment() const {
    const auto view = scene_.registry().view<const scene::EnvironmentComponent>();
    if (view.empty()) return std::nullopt;
    return BoundEntity{ scene::Entity{ view.front(), scene_ }, schema_ }.get_component("environment");
}

} // namespace vulcal::script::lua
