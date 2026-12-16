#include "script/lua/lua_entity.h"

#include "scene/components.h"
#include "scene/scene_schema.h"
#include "script/lua/lua_value.h"

#include <algorithm>
#include <stdexcept>

namespace vulcal::script::lua {

BoundEntity::BoundEntity(scene::Entity entity, const scene::SceneSchema& schema)
        : entity_(entity), schema_(&schema) {}

std::string BoundEntity::name() const { return require_component<scene::TagComponent>(entity_, "tag").name_; }
std::string BoundEntity::id() const { return require_component<scene::IDComponent>(entity_, "id").id_.to_string(); }
bool BoundEntity::valid() const { return entity_.valid(); }

std::tuple<float, float, float> BoundEntity::get_translation() const {
    const auto& value = require_component<scene::TransformComponent>(entity_, "transform").translation_;
    return { value.x, value.y, value.z };
}

void BoundEntity::set_translation(float x, float y, float z) {
    require_component<scene::TransformComponent>(entity_, "transform").translation_ = { x, y, z };
}

std::tuple<float, float, float> BoundEntity::get_rotation() const {
    const auto& q    = require_component<scene::TransformComponent>(entity_, "transform").rotation_;
    const auto euler = glm::eulerAngles(q);
    return { euler.x, euler.y, euler.z };
}

void BoundEntity::set_rotation(float x, float y, float z) {
    require_component<scene::TransformComponent>(entity_, "transform").rotation_ = glm::quat(glm::vec3{ x, y, z });
}

std::tuple<float, float, float> BoundEntity::get_scale() const {
    const auto& value = require_component<scene::TransformComponent>(entity_, "transform").scale_;
    return { value.x, value.y, value.z };
}

void BoundEntity::set_scale(float x, float y, float z) {
    require_component<scene::TransformComponent>(entity_, "transform").scale_ = { x, y, z };
}

std::optional<BoundEntity> BoundEntity::get_parent() const {
    if (!valid()) throw std::runtime_error("entity is invalid");
    const auto parent = entity_.parent();
    if (!parent) return std::nullopt;
    return BoundEntity{ parent, *schema_ };
}

void BoundEntity::set_parent(std::optional<BoundEntity> new_parent, std::optional<bool> keep_world_transform) {
    if (!valid()) throw std::runtime_error("entity is invalid");
    const auto parent_entity = new_parent ? new_parent->entity_ : scene::Entity{};
    entity_.set_parent(parent_entity, keep_world_transform.value_or(true));
}

std::vector<BoundEntity> BoundEntity::children() const {
    if (!valid()) throw std::runtime_error("entity is invalid");
    const auto list = entity_.children();
    std::vector<BoundEntity> result;
    result.reserve(list.size());
    for (const auto child: list) result.emplace_back(child, *schema_);
    return result;
}

void BoundEntity::destroy() {
    if (entity_.valid()) entity_.scene().destroy_entity(entity_);
}

std::optional<BoundComponent> BoundEntity::get_component(std::string_view key) const {
    const auto* binding = schema_->find_binding(key);
    if (!binding || !valid() || !binding->find_(entity_.scene().registry(), entity_.handle())) return std::nullopt;
    const auto& types = schema_->registry();
    const auto& type = types.get(binding->type_);
    if (!type.attributes().has<reflect::ScriptAttachable>() &&
        std::ranges::none_of(type.properties(), [](const reflect::PropertyInfo& property) {
            return property.attributes().has<reflect::Script>();
        })) return std::nullopt;
    return BoundComponent{ entity_, types, type, binding->get_ };
}

bool BoundEntity::has_component(std::string_view key) const { return get_component(key).has_value(); }

const scene::ComponentBinding& BoundEntity::require_attachable(std::string_view key) const {
    if (!valid()) throw std::runtime_error("entity is invalid");
    const auto* binding = schema_->find_binding(key);
    if (!binding || binding->required_ || !schema_->registry().get(binding->type_).attributes().has<reflect::ScriptAttachable>()) {
        throw std::invalid_argument("Scripts cannot add or remove component '" + std::string(key) + "'");
    }
    return *binding;
}

BoundComponent BoundEntity::add_component(std::string_view key) {
    const auto& binding = require_attachable(key);
    binding.attach_(entity_);
    const auto& types = schema_->registry();
    return BoundComponent{ entity_, types, types.get(binding.type_), binding.get_ };
}

bool BoundEntity::remove_component(std::string_view key) {
    const auto& binding = require_attachable(key);
    if (!binding.find_(entity_.scene().registry(), entity_.handle())) return false;
    binding.remove_(entity_);
    return true;
}

BoundComponent BoundEntity::add_sprite(const std::string& texture_id) {
    const asset::TextureAssetID id{ texture_id.empty() ? base::UUID{} : parse_uuid(texture_id) };
    auto sprite = add_component("sprite_renderer");
    entity_.get_component<scene::SpriteRendererComponent>().texture_asset_id_ = id;
    return sprite;
}

BoundComponent BoundEntity::add_mesh(const std::string& mesh_id, const std::string& material_id) {
    const asset::MeshAssetID parsed_mesh{ parse_uuid(mesh_id) };
    const asset::MaterialAssetID parsed_material{ parse_uuid(material_id) };
    auto proxy = add_component("mesh_renderer");
    auto& mesh = entity_.get_component<scene::MeshRendererComponent>();
    mesh.mesh_asset_id_ = parsed_mesh;
    mesh.material_asset_id_ = parsed_material;
    return proxy;
}

BoundComponent BoundEntity::add_audio_source(const std::string& audio_id) {
    const asset::AudioAssetID id{ audio_id.empty() ? base::UUID{} : parse_uuid(audio_id) };
    auto proxy = add_component("audio_source");
    entity_.get_component<scene::AudioSourceComponent>().audio_asset_id_ = id;
    return proxy;
}

} // namespace vulcal::script::lua
