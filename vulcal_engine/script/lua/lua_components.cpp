#include "script/lua/lua_components.h"

#include "reflection/registry.h"
#include "scene/components.h"
#include "script/lua/lua_value.h"

#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <sol/sol.hpp>
#include <stdexcept>
#include <string>
#include <utility>

namespace vulcal::script::lua {
namespace {

// Camera shortcuts use the active projection and degrees; schema keys always
// address the native field (including perspective_fov_y in radians).
std::string_view property_key(reflect::ValueRef object, std::string_view name) {
    if (object.type() == typeid(scene::CameraComponent)) {
        const auto& camera = object.get<scene::CameraComponent>();
        const bool perspective = camera.projection_type_ == scene::CameraComponent::ProjectionType::Perspective;
        if (name == "near") return perspective ? "perspective_near" : "orthographic_near";
        if (name == "far") return perspective ? "perspective_far" : "orthographic_far";
        if (name == "fov") return "perspective_fov_y";
        if (name == "left") return "orthographic_left";
        if (name == "right") return "orthographic_right";
        if (name == "bottom") return "orthographic_bottom";
        if (name == "top") return "orthographic_top";
    } else if (object.type() == typeid(scene::SpriteRendererComponent) && name == "texture_id") {
        return "texture_asset_id";
    } else if (object.type() == typeid(scene::MeshRendererComponent)) {
        if (name == "mesh_id") return "mesh_asset_id";
        if (name == "material_id") return "material_asset_id";
    }
    return name;
}

template<typename F>
auto access(const BoundComponent& component, std::string_view name, bool writing, F operation) {
    try {
        const auto object = component.get_(component.entity_);
        const auto& property = component.type_.get_property(property_key(object, name));
        const auto* script = property.attributes().find<reflect::Script>();
        if (!script) throw std::invalid_argument("Property is not exposed to scripts");
        const auto field = property.bind(object);
        if (writing && (script->read_only_ || field.read_only())) throw std::logic_error("Property is read-only");
        const bool degrees = object.type() == typeid(scene::CameraComponent) && name == "fov";
        return operation(field, property, degrees);
    } catch (const std::exception& error) {
        throw std::runtime_error(std::string(component.type_.id()) + "." + std::string(name) + ": " + error.what());
    }
}

template<typename T, typename Object>
T number(const Object& value) {
    if (value.get_type() != sol::type::number) throw std::invalid_argument("Expected a number");
    const double n = value.template as<double>();
    if (!std::isfinite(n) || std::abs(n) > std::numeric_limits<T>::max()) {
        throw std::out_of_range("Expected a finite number in range");
    }
    return static_cast<T>(n);
}

template<typename T>
T integer(sol::stack_object value) {
    // Lua integers are signed. Only uint64 needs a decimal string escape hatch.
    if constexpr (std::is_same_v<T, std::uint64_t>) {
        if (value.get_type() == sol::type::string) {
            const auto text = value.as<std::string_view>();
            T result{};
            const auto end = text.data() + text.size();
            const auto parsed = std::from_chars(text.data(), end, result);
            if (parsed.ec == std::errc{} && parsed.ptr == end) return result;
        }
    }
    int valid = 0;
    if (value.get_type() == sol::type::number) {
        const auto n = lua_tointegerx(value.lua_state(), value.stack_index(), &valid);
        if (valid && std::in_range<T>(n)) return static_cast<T>(n);
    }
    throw std::invalid_argument("Expected an integer in range");
}

template<glm::length_t N>
glm::vec<N, float> read_vector(sol::stack_object value, bool color) {
    if (value.get_type() != sol::type::table) throw std::invalid_argument("Expected a vector table");
    glm::vec<N, float> result{ 1.0f };
    unsigned mask = 0;
    // Use raw iteration, not #t or t[i]: sparse arrays and metamethods must
    // never cause partial writes or invoke Lua while a field is borrowed.
    for (const auto& [index, element]: value.as<sol::table>()) {
        const auto i = number<double>(index);
        if (i < 1 || i > N || std::trunc(i) != i) throw std::invalid_argument("Invalid vector index");
        const int axis = static_cast<int>(i) - 1;
        result[axis] = number<float>(element);
        mask |= 1u << axis;
    }
    if (mask != (1u << N) - 1 && !(N == 4 && color && mask == 7)) {
        throw std::invalid_argument("Expected " + std::to_string(N) + " vector elements");
    }
    return result;
}

template<glm::length_t N>
sol::object write_vector(sol::state_view lua, glm::vec<N, float> vector) {
    auto table = lua.create_table(N, 0);
    for (int i = 0; i < N; ++i) table.raw_set(i + 1, vector[i]);
    return table;
}

} // namespace

sol::object BoundComponent::read(std::string_view name, sol::this_state state) const {
    return access(*this, name, false, [&](reflect::ValueRef field, const auto&, bool degrees) -> sol::object {
        const auto type = field.type();
        const auto push = [state](auto value) { return sol::make_object(state, value); };
        if (type == typeid(bool)) return push(field.get<bool>());
        if (type == typeid(float)) return push(degrees ? glm::degrees(field.get<float>()) : field.get<float>());
        if (type == typeid(double)) return push(field.get<double>());
        if (type == typeid(std::int32_t)) return push(field.get<std::int32_t>());
        if (type == typeid(std::uint32_t)) return push(field.get<std::uint32_t>());
        if (type == typeid(std::int64_t)) return push(field.get<std::int64_t>());
        if (type == typeid(std::uint64_t)) {
            const auto n = field.get<std::uint64_t>();
            if (!std::in_range<lua_Integer>(n)) return push(std::to_string(n));
            return push(static_cast<lua_Integer>(n));
        }
        if (type == typeid(std::string)) return push(field.get<std::string>());
        if (type == typeid(glm::vec2)) return write_vector(state, field.get<glm::vec2>());
        if (type == typeid(glm::vec3)) return write_vector(state, field.get<glm::vec3>());
        if (type == typeid(glm::vec4)) return write_vector(state, field.get<glm::vec4>());
        if (type == typeid(glm::quat)) {
            const auto q = field.get<glm::quat>();
            return write_vector(state, glm::vec4{ q.x, q.y, q.z, q.w });
        }
        if (type == typeid(asset::TextureAssetID)) return push(field.get<asset::TextureAssetID>().to_string());
        if (type == typeid(asset::AudioAssetID)) return push(field.get<asset::AudioAssetID>().to_string());
        if (type == typeid(asset::MeshAssetID)) return push(field.get<asset::MeshAssetID>().to_string());
        if (type == typeid(asset::MaterialAssetID)) return push(field.get<asset::MaterialAssetID>().to_string());
        if (const auto* info = types_.find(type); info && info->is_enum()) return push(info->enum_name(field));
        throw std::invalid_argument("Unsupported Lua property type");
    });
}

void BoundComponent::write(std::string_view name, sol::stack_object value) const {
    access(*this, name, true, [&](reflect::ValueRef field, const reflect::PropertyInfo& property, bool degrees) {
        const auto type = field.type();
        if (type == typeid(bool)) {
            if (value.get_type() != sol::type::boolean) throw std::invalid_argument("Expected a boolean");
            return field.set(value.as<bool>());
        }
        if (type == typeid(float)) {
            const float n = number<float>(value);
            return field.set(degrees ? glm::radians(n) : n);
        }
        if (type == typeid(double)) return field.set(number<double>(value));
        if (type == typeid(std::int32_t)) return field.set(integer<std::int32_t>(value));
        if (type == typeid(std::uint32_t)) return field.set(integer<std::uint32_t>(value));
        if (type == typeid(std::int64_t)) return field.set(integer<std::int64_t>(value));
        if (type == typeid(std::uint64_t)) return field.set(integer<std::uint64_t>(value));
        if (type == typeid(glm::vec2)) return field.set(read_vector<2>(value, false));
        if (type == typeid(glm::vec3)) return field.set(read_vector<3>(value, false));
        if (type == typeid(glm::vec4)) return field.set(read_vector<4>(value, property.attributes().has<reflect::Color>()));
        if (type == typeid(glm::quat)) {
            const auto v = read_vector<4>(value, false);
            const glm::quat q{ v.w, v.x, v.y, v.z };
            if (glm::dot(q, q) <= 0.0f) throw std::invalid_argument("Expected a non-zero quaternion");
            return field.set(glm::normalize(q));
        }
        if (value.get_type() != sol::type::string) throw std::invalid_argument("Expected a string");
        const auto text = value.as<std::string>();
        if (type == typeid(std::string)) return field.set(text);
        if (type == typeid(asset::TextureAssetID)) return field.set(asset::TextureAssetID{ parse_uuid(text) });
        if (type == typeid(asset::AudioAssetID)) return field.set(asset::AudioAssetID{ parse_uuid(text) });
        if (type == typeid(asset::MeshAssetID)) return field.set(asset::MeshAssetID{ parse_uuid(text) });
        if (type == typeid(asset::MaterialAssetID)) return field.set(asset::MaterialAssetID{ parse_uuid(text) });
        if (const auto* info = types_.find(type); info && info->is_enum()) return info->get_value(text).apply(field);
        throw std::invalid_argument("Unsupported Lua property type");
    });
}

} // namespace vulcal::script::lua
