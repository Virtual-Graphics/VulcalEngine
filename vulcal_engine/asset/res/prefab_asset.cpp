#include "asset/res/prefab_asset.h"

#include "base/logger.h"
#include "base/path_utils.h"
#include "resource/directory_provider.h"
#include "scene/components.h"
#include "scene/scene.h"
#include "scene/scene_schema.h"
#include "serialization/reflected_yaml.h"

#include <cstdint>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <yaml-cpp/yaml.h>

namespace vulcal::asset {
namespace {

constexpr std::uint32_t prefab_format_version = 1;

void serialize_subtree(const entt::registry& registry, entt::entity entity, const scene::SceneSchema& schema,
                       YAML::Node& entities) {
    if (!registry.valid(entity)) return;
    YAML::Node node;
    node["id"]   = registry.get<scene::IDComponent>(entity).id_.value();
    node["name"] = registry.get<scene::TagComponent>(entity).name_;
    const auto* hierarchy = registry.try_get<scene::HierarchyComponent>(entity);
    if (hierarchy && hierarchy->parent_ != entt::null && registry.valid(hierarchy->parent_)) {
        node["parent"] = registry.get<scene::IDComponent>(hierarchy->parent_).id_.value();
    }
    for (const auto& binding: schema.components()) {
        if (const auto component = binding.find_(registry, entity)) {
            node[binding.key_] = serialization::write_yaml(schema.registry(), *component);
        } else if (binding.required_) {
            throw std::runtime_error("Missing required prefab component '" + binding.key_ + "'");
        }
    }
    entities.push_back(node);

    if (hierarchy) {
        for (const auto child: hierarchy->children_) {
            serialize_subtree(registry, child, schema, entities);
        }
    }
}

void validate_yaml(const std::string& text) {
    const auto root = YAML::Load(text);
    if (!root.IsMap() || !root["format_version"] || root["format_version"].as<std::uint32_t>() != prefab_format_version) {
        throw std::runtime_error("Unsupported prefab format version");
    }
    if (!root["entities"] || !root["entities"].IsSequence()) {
        throw std::runtime_error("Prefab is missing entities sequence");
    }
}

} // namespace

PrefabData PrefabAsset::from_scene(const scene::Scene& scene, const scene::SceneSchema& schema) {
    YAML::Node root;
    root["format_version"] = prefab_format_version;
    auto entities = root["entities"] = YAML::Node(YAML::NodeType::Sequence);
    const auto& registry             = scene.registry();
    for (const auto entity: registry.view<const scene::IDComponent, const scene::TagComponent, const scene::HierarchyComponent>()) {
        if (registry.get<scene::HierarchyComponent>(entity).parent_ == entt::null) {
            serialize_subtree(registry, entity, schema, entities);
        }
    }
    std::ostringstream out;
    out << root;
    return PrefabData{ .yaml_ = out.str() };
}

PrefabData PrefabAsset::read(const std::filesystem::path& path) {
    base::log::debug("[asset][prefab] reading {}", path.string());
    const auto absolute = std::filesystem::absolute(path);
    const resource::DirectoryProvider resources(absolute.parent_path());
    return read(resources.read_binary(base::path_to_utf8(absolute.filename())));
}

PrefabData PrefabAsset::read(std::span<const std::byte> data) {
    std::string text(reinterpret_cast<const char*>(data.data()), data.size());
    try {
        validate_yaml(text);
    } catch (const YAML::Exception& error) {
        throw std::runtime_error("Invalid prefab data: " + std::string(error.what()));
    }
    return PrefabData{ .yaml_ = std::move(text) };
}

void PrefabAsset::write(const std::filesystem::path& path, const PrefabData& prefab) {
    try {
        validate_yaml(prefab.yaml_);
    } catch (const YAML::Exception& error) {
        throw std::invalid_argument("Invalid prefab data: " + std::string(error.what()));
    }
    if (!path.parent_path().empty()) {
        std::filesystem::create_directories(path.parent_path());
    }
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) {
        throw std::runtime_error("Could not create runtime prefab file: " + path.string());
    }
    output.write(prefab.yaml_.data(), static_cast<std::streamsize>(prefab.yaml_.size()));
    if (!output) {
        throw std::runtime_error("Could not write runtime prefab file: " + path.string());
    }
    base::log::debug("[asset][prefab] wrote {} ({} bytes)", path.string(), prefab.yaml_.size());
}

} // namespace vulcal::asset
