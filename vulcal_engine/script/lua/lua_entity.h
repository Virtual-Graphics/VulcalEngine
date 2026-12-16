#pragma once

#include "script/lua/lua_components.h"

#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace vulcal::scene {
class SceneSchema;
struct ComponentBinding;
}

namespace vulcal::script::lua {

class BoundEntity {
public:
    BoundEntity(scene::Entity entity, const scene::SceneSchema& schema);

    std::string name() const;
    std::string id() const;
    bool valid() const;

    std::tuple<float, float, float> get_translation() const;
    void set_translation(float x, float y, float z);
    std::tuple<float, float, float> get_rotation() const;
    void set_rotation(float x, float y, float z);
    std::tuple<float, float, float> get_scale() const;
    void set_scale(float x, float y, float z);

    std::optional<BoundEntity> get_parent() const;
    void set_parent(std::optional<BoundEntity> new_parent, std::optional<bool> keep_world_transform);
    std::vector<BoundEntity> children() const;

    void destroy();

    std::optional<BoundComponent> get_component(std::string_view key) const;
    bool has_component(std::string_view key) const;
    BoundComponent add_component(std::string_view key);
    bool remove_component(std::string_view key);

    BoundComponent add_sprite(const std::string& texture_id);
    BoundComponent add_mesh(const std::string& mesh_id, const std::string& material_id);
    BoundComponent add_audio_source(const std::string& audio_id);

    scene::Entity native_entity() const { return entity_; }

private:
    const scene::ComponentBinding& require_attachable(std::string_view key) const;
    scene::Entity entity_;
    const scene::SceneSchema* schema_;
};

} // namespace vulcal::script::lua
