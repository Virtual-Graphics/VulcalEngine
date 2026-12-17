#include "serialization/reflected_yaml.h"

#include "asset/asset_id.h"
#include "base/yaml.h"
#include "reflection/registry.h"
#include "serialization/attributes.h"

#include <cstdint>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

namespace vulcal::serialization {
namespace {

// Only leaf types with a defined wire format belong here. Enum operations come
// from the registry, so this code never needs to include component definitions.
template<typename... Types, typename Visitor>
bool dispatch(reflect::ValueRef value, Visitor& visit) {
    const auto match = [&]<typename T>(std::type_identity<T> tag) {
        if (value.type() != typeid(T)) { 
            return false;
        }
        visit(tag);
        return true;
    };
    return (match(std::type_identity<Types>{}) || ...);
}

template<typename Visitor>
void visit_fields(const reflect::Registry& types, reflect::ValueRef object, Visitor visit) {
    const auto& type = types.get(object.type());
    if (type.is_enum()) { 
        throw std::invalid_argument("Expected a reflected object, not an enum");
    }
    for (const auto& property: type.properties()) {
        if (property.attributes().has<reflect::Transient>()) { 
            continue;
        }
        try {
            if (property.read_only()) { 
                throw std::runtime_error("Read-only properties must be transient");
            }
            const auto field = property.bind(object);
            auto leaf = [&](auto tag) { 
                visit(property, field, tag); 
            };
            if (dispatch<
                bool, float, double, 
                std::int32_t, std::uint32_t, std::int64_t, std::uint64_t,
                std::string, glm::vec2, glm::vec3, glm::vec4, glm::quat, 
                asset::TextureAssetID,
                asset::AudioAssetID,
                asset::FontAssetID,
                asset::MeshAssetID, 
                asset::MaterialAssetID,
                std::vector<asset::MaterialAssetID>>(field, leaf)) 
            { 
                continue;
            }

            const auto* info = types.find(field.type());
            if (!info || !info->is_enum()) { 
                throw std::runtime_error("Unsupported or unregistered YAML property type");
            }
            visit(property, field, *info);
        } catch (const std::exception& error) {
            throw std::runtime_error(std::string(type.id()) + "." + std::string(property.name()) + ": " + error.what());
        }
    }
}

template<typename T>
YAML::Node encode(reflect::ValueRef field, std::type_identity<T>) {
    return YAML::Node(field.get<T>());
}

template<typename T>
void decode(const YAML::Node& data, const reflect::PropertyInfo&, reflect::ValueRef field, std::type_identity<T>) {
    if (!data.IsScalar()) { 
        throw std::runtime_error("Expected a YAML scalar");
    }
    field.set(data.as<T>());
}

template<glm::length_t N>
YAML::Node encode(reflect::ValueRef field, std::type_identity<glm::vec<N, float>>) {
    return base::yaml::write_vec(field.get<glm::vec<N, float>>());
}

template<glm::length_t N>
void decode(const YAML::Node& data, const reflect::PropertyInfo& property, reflect::ValueRef field, std::type_identity<glm::vec<N, float>>) {
    field.set(base::yaml::read_vec_values<N>(data, property.name()));
}

YAML::Node encode(reflect::ValueRef field, std::type_identity<glm::quat>) {
    return base::yaml::write_quat(field.get<glm::quat>());
}

void decode(const YAML::Node& data, const reflect::PropertyInfo& property, reflect::ValueRef field,
            std::type_identity<glm::quat>) {
    field.set(base::yaml::read_quat_values(data, property.name()));
}

template<typename Tag>
YAML::Node encode(reflect::ValueRef field, std::type_identity<asset::AssetID<Tag>>) {
    return YAML::Node(field.get<asset::AssetID<Tag>>().value());
}

template<typename Tag>
void decode(const YAML::Node& data, const reflect::PropertyInfo&, reflect::ValueRef field, std::type_identity<asset::AssetID<Tag>>) {
    field.set(asset::AssetID<Tag>{ data.as<std::uint64_t>() });
}

YAML::Node encode(reflect::ValueRef field, std::type_identity<std::vector<asset::MaterialAssetID>>) {
    YAML::Node seq(YAML::NodeType::Sequence);
    seq.SetStyle(YAML::EmitterStyle::Flow);
    for (const auto& id: field.get<std::vector<asset::MaterialAssetID>>()) {
        seq.push_back(id.value());
    }
    return seq;
}

void decode(const YAML::Node& data, const reflect::PropertyInfo&, reflect::ValueRef field,
            std::type_identity<std::vector<asset::MaterialAssetID>>) {
    if (!data.IsSequence()) throw std::runtime_error("Expected a YAML sequence of material asset IDs");
    std::vector<asset::MaterialAssetID> ids;
    ids.reserve(data.size());
    for (const auto& entry: data) {
        ids.emplace_back(entry.as<std::uint64_t>());
    }
    field.set(std::move(ids));
}

YAML::Node encode(reflect::ValueRef field, const reflect::TypeInfo& type) {
    return YAML::Node(std::string(type.enum_name(field)));
}

void decode(const YAML::Node& data, const reflect::PropertyInfo& property, reflect::ValueRef field, const reflect::TypeInfo& type) {
    if (!data.IsScalar()) { 
        throw std::runtime_error("Expected an enum name");
    }
    const auto& name = data.Scalar();
    if (const auto* entry = type.find_value(name)) {
        entry->apply(field);
    } else if (const auto* fallback = property.attributes().find<EnumFallback>()) {
        type.get_value(fallback->name_).apply(field);
    } else {
        throw std::runtime_error("Unknown enumerator '" + name + "' for '" + std::string(type.id()) + "'");
    }
}

} // namespace

YAML::Node write_yaml(const reflect::Registry& types, reflect::ValueRef object) {
    YAML::Node node(YAML::NodeType::Map);
    visit_fields(
        types, object, 
        [&](const reflect::PropertyInfo& property, reflect::ValueRef field, const auto& codec) {
            node[std::string(property.name())] = encode(field, codec);
        }
    );
    return node;
}

void read_yaml(const reflect::Registry& types, const YAML::Node& node, reflect::ValueRef object) {
    if (object.read_only()) {
        throw std::logic_error("Cannot deserialize into a read-only object");
    }
    if (!node.IsMap()) {
        throw std::runtime_error("Expected a YAML map for '" + std::string(types.get(object.type()).id()) + "'");
    }
    visit_fields(
        types, object, 
        [&](const reflect::PropertyInfo& property, reflect::ValueRef field, const auto& codec) {
            const auto data = node[std::string(property.name())];
            if (!data) {
                if (property.attributes().has<OptionalField>()) {
                    return;
                }
                throw std::runtime_error("Missing required field");
            }
            decode(data, property, field, codec);
        }
    );
}

} // namespace vulcal::serialization
