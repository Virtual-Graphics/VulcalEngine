#include "scene/scene_serializer.h"

#include "base/logger.h"
#include "base/path_utils.h"
#include "base/profiler.h"
#include "resource/directory_provider.h"
#include "resource/resource_provider.h"
#include "scene/scene_schema.h"
#include "serialization/reflected_yaml.h"

#include <cstdint>
#include <fstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
#include <yaml-cpp/yaml.h>

namespace vulcal::scene {
namespace {
constexpr std::uint32_t scene_format_version = 1;

void serialize_subtree(const entt::registry& registry, entt::entity entity, const SceneSchema& schema, YAML::Node& entities) {
    if (!registry.valid(entity)) return;
    YAML::Node node;
    node["id"]   = registry.get<IDComponent>(entity).id_.value();
    node["name"] = registry.get<TagComponent>(entity).name_;
    const auto* hierarchy = registry.try_get<HierarchyComponent>(entity);
    if (hierarchy && hierarchy->parent_ != entt::null && registry.valid(hierarchy->parent_)) {
        node["parent"] = registry.get<IDComponent>(hierarchy->parent_).id_.value();
    }
    for (const auto& binding: schema.components()) {
        if (const auto component = binding.find_(registry, entity)) {
            node[binding.key_] = serialization::write_yaml(schema.registry(), *component);
        } else if (binding.required_) {
            throw std::runtime_error("Missing required scene component '" + binding.key_ + "'");
        }
    }
    entities.push_back(node);

    if (hierarchy) {
        for (const auto child: hierarchy->children_) {
            serialize_subtree(registry, child, schema, entities);
        }
    }
}

} // namespace

void SceneSerializer::serialize(const Scene& scene, const std::filesystem::path& path, const SceneSchema& schema) {
    VULCAL_PROFILE_SCOPE();
    YAML::Node root;
    root["format_version"] = scene_format_version;
    auto entities = root["entities"] = YAML::Node(YAML::NodeType::Sequence);
    const auto& registry             = scene.registry();
    for (const auto entity: registry.view<const IDComponent, const TagComponent, const HierarchyComponent>()) {
        if (registry.get<HierarchyComponent>(entity).parent_ == entt::null) {
            serialize_subtree(registry, entity, schema, entities);
        }
    }
    base::log::debug("[scene] writing {} (version {}, {} entities)", base::path_to_utf8(path), scene_format_version, entities.size());
    std::ofstream output(path, std::ios::binary);
    output << root;
    output.close();
    if (!output) throw std::runtime_error("Could not write scene: " + base::path_to_utf8(path));
}

std::unique_ptr<Scene> SceneSerializer::deserialize(const std::filesystem::path& path, const SceneSchema& schema) {
    VULCAL_PROFILE_SCOPE();
    base::log::debug("[scene] reading {}", base::path_to_utf8(path));
    const auto absolute = std::filesystem::absolute(path);
    const resource::DirectoryProvider resources(absolute.parent_path());
    return deserialize(resources, base::path_to_utf8(absolute.filename()), schema);
}

std::unique_ptr<Scene> SceneSerializer::deserialize(const resource::ResourceProvider& resources, std::string_view logical_path,
                                                     const SceneSchema& schema) {
    VULCAL_PROFILE_SCOPE();
    base::log::debug("[scene] reading {}", logical_path);
    const auto root    = YAML::Load(resources.read_text(logical_path));
    const auto version = root["format_version"].as<std::uint32_t>();
    if (version != scene_format_version) throw std::runtime_error("Unsupported scene format version");
    const auto entities = root["entities"];
    auto scene          = std::make_unique<Scene>();

    std::unordered_map<std::uint64_t, Entity> by_id;
    std::vector<std::pair<Entity, std::uint64_t>> pending_parents;

    for (const auto& node: entities) {
        const auto id                           = node["id"].as<std::uint64_t>();
        auto entity                             = scene->create_entity(node["name"].as<std::string>());
        entity.get_component<IDComponent>().id_ = base::UUID{ id };
        for (const auto& binding: schema.components()) {
            if (const auto data = node[binding.key_]) {
                serialization::read_yaml(schema.registry(), data, binding.attach_(entity));
            } else if (binding.required_) {
                throw std::runtime_error("Missing required scene component '" + binding.key_ + "'");
            }
        }
        by_id.emplace(id, entity);
        if (const auto parent = node["parent"]) {
            pending_parents.emplace_back(entity, parent.as<std::uint64_t>());
        }
    }

    for (const auto& [child, parent_id]: pending_parents) {
        const auto it = by_id.find(parent_id);
        if (it == by_id.end()) {
            throw std::runtime_error("Scene references unknown parent entity ID: " + std::to_string(parent_id));
        }
        scene->set_parent(child, it->second, false);
    }

    base::log::debug("[scene] read {} (version {}, {} entities)", logical_path, version, entities.size());
    return scene;
}
} // namespace vulcal::scene
