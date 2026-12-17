#include "asset/asset_registry.h"

#include "base/logger.h"
#include "base/path_utils.h"
#include "base/yaml.h"
#include "resource/resource_provider.h"

#include <algorithm>
#include <stdexcept>
#include <vector>

namespace vulcal::asset {
namespace {

const char* asset_type_name(AssetType type) noexcept {
    switch (type) {
        case AssetType::Mesh:     return "mesh";
        case AssetType::Material: return "material";
        case AssetType::Texture:  return "texture";
        case AssetType::Prefab:   return "prefab";
        case AssetType::Audio:    return "audio";
        case AssetType::Font:     return "font";
    }
    return "mesh";
}

bool parse_asset_type(std::string_view name, AssetType& out) noexcept {
    if (name == "mesh")     { out = AssetType::Mesh;     return true; }
    if (name == "material") { out = AssetType::Material; return true; }
    if (name == "texture")  { out = AssetType::Texture;  return true; }
    if (name == "prefab")   { out = AssetType::Prefab;   return true; }
    if (name == "audio")    { out = AssetType::Audio;    return true; }
    if (name == "font")     { out = AssetType::Font;     return true; }
    return false;
}

} // namespace

std::string AssetRegistry::normalize_path(std::string_view path) {
    std::string out(path);
    std::replace(out.begin(), out.end(), '\\', '/');
    while (out.size() >= 2 && out[0] == '.' && out[1] == '/') {
        out.erase(0, 2);
    }
    while (!out.empty() && out.front() == '/') {
        out.erase(0, 1);
    }
    return out;
}

void AssetRegistry::clear() noexcept {
    path_to_entry_.clear();
    id_to_entry_.clear();
}

void AssetRegistry::register_entry(std::string_view logical_path, std::uint64_t id, AssetType type) {
    if (id == 0 || logical_path.empty()) return;
    const std::string normalized = normalize_path(logical_path);
    if (normalized.empty()) return;

    // Remove stale mapping if this path or ID was previously registered.
    if (const auto it = path_to_entry_.find(normalized); it != path_to_entry_.end()) {
        id_to_entry_.erase(it->second.id_);
        path_to_entry_.erase(it);
    }
    if (const auto it = id_to_entry_.find(id); it != id_to_entry_.end()) {
        path_to_entry_.erase(it->second.path_);
        id_to_entry_.erase(it);
    }

    AssetRegistryEntry entry{ .id_ = id, .type_ = type, .path_ = normalized };
    path_to_entry_.emplace(normalized, entry);
    id_to_entry_.emplace(id, std::move(entry));
}

std::optional<AssetRegistryEntry> AssetRegistry::find_by_path(std::string_view logical_path) const {
    const std::string normalized = normalize_path(logical_path);
    if (const auto it = path_to_entry_.find(normalized); it != path_to_entry_.end()) {
        return it->second;
    }
    return std::nullopt;
}

std::optional<AssetRegistryEntry> AssetRegistry::find_by_id(std::uint64_t id) const {
    if (const auto it = id_to_entry_.find(id); it != id_to_entry_.end()) {
        return it->second;
    }
    return std::nullopt;
}

void AssetRegistry::scan_meta_files(const std::filesystem::path& assets_dir, const std::filesystem::path& project_root) {
    clear();
    std::error_code ec;
    if (assets_dir.empty() || !std::filesystem::is_directory(assets_dir, ec) || ec) {
        return;
    }

    const auto canonical_root = std::filesystem::weakly_canonical(project_root, ec);
    const auto canonical_assets = std::filesystem::weakly_canonical(assets_dir, ec);
    if (ec) return;

    for (std::filesystem::recursive_directory_iterator it(canonical_assets, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec) || ec) continue;
        const auto& meta_path = it->path();
        if (meta_path.extension() != ".meta") continue;

        auto source_path = meta_path;
        source_path.replace_extension(); // strips ".meta"

        const auto rel = std::filesystem::relative(source_path, canonical_root, ec);
        if (ec || rel.empty()) continue;

        try {
            const YAML::Node root = YAML::LoadFile(meta_path.string());
            if (!root || !root.IsMap()) continue;
            const auto id_node   = root["id"];
            const auto type_node = root["type"];
            if (!id_node || !type_node) continue;

            AssetType type{};
            if (!parse_asset_type(type_node.as<std::string>(), type)) continue;
            const auto id = id_node.as<std::uint64_t>();
            register_entry(base::path_to_utf8(rel), id, type);
        } catch (const std::exception& error) {
            base::log::warn("[asset][registry] skipping invalid meta {}: {}", meta_path.string(), error.what());
        }
    }
}

std::string AssetRegistry::to_yaml() const {
    std::vector<AssetRegistryEntry> sorted;
    sorted.reserve(path_to_entry_.size());
    for (const auto& [path, entry] : path_to_entry_) {
        sorted.push_back(entry);
    }
    std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) {
        return a.path_ < b.path_;
    });

    YAML::Emitter out;
    out << YAML::BeginMap;
    out << YAML::Key << "format_version" << YAML::Value << std::uint32_t{ 1 };
    out << YAML::Key << "assets" << YAML::Value << YAML::BeginSeq;
    for (const auto& entry : sorted) {
        out << YAML::BeginMap;
        out << YAML::Key << "path" << YAML::Value << entry.path_;
        out << YAML::Key << "id" << YAML::Value << entry.id_;
        out << YAML::Key << "type" << YAML::Value << asset_type_name(entry.type_);
        out << YAML::EndMap;
    }
    out << YAML::EndSeq;
    out << YAML::EndMap;
    return out.c_str();
}

void AssetRegistry::load_from_yaml(std::string_view yaml_text) {
    clear();
    if (yaml_text.empty()) return;
    const YAML::Node root = YAML::Load(std::string(yaml_text));
    if (!root || !root.IsMap()) return;
    const auto assets = root["assets"];
    if (!assets || !assets.IsSequence()) return;
    for (const auto& node : assets) {
        if (!node.IsMap()) continue;
        const auto path_node = node["path"];
        const auto id_node   = node["id"];
        const auto type_node = node["type"];
        if (!path_node || !id_node || !type_node) continue;
        AssetType type{};
        if (!parse_asset_type(type_node.as<std::string>(), type)) continue;
        register_entry(path_node.as<std::string>(), id_node.as<std::uint64_t>(), type);
    }
}

bool AssetRegistry::load_from_provider(const resource::ResourceProvider& resources, std::string_view logical_path) {
    if (!resources.contains(logical_path)) {
        clear();
        return false;
    }
    load_from_yaml(resources.read_text(logical_path));
    return true;
}

} // namespace vulcal::asset
