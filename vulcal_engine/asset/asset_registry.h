#pragma once

#include "asset/asset_id.h"
#include "asset/asset_type.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace vulcal::resource {
class ResourceProvider;
}

namespace vulcal::asset {

struct AssetRegistryEntry {
    std::uint64_t id_   = 0;
    AssetType     type_ = AssetType::Mesh;
    std::string   path_;
};

// Lightweight bidirectional index between normalized logical asset paths
// (e.g. "assets/prefabs/enemy.vprefab") and persistent AssetIDs (uint64).
// Acts as the human/script-friendly lookup table on top of AssetManager.
class AssetRegistry {
public:
    static constexpr std::string_view kDefaultFileName = "asset_registry.yaml";

    void clear() noexcept;
    bool empty() const noexcept { return path_to_entry_.empty(); }
    std::size_t size() const noexcept { return path_to_entry_.size(); }

    void register_entry(std::string_view logical_path, std::uint64_t id, AssetType type);

    std::optional<AssetRegistryEntry> find_by_path(std::string_view logical_path) const;
    std::optional<AssetRegistryEntry> find_by_id(std::uint64_t id) const;

    template<typename Tag>
    std::optional<AssetID<Tag>> find_id(std::string_view logical_path) const {
        if (const auto entry = find_by_path(logical_path)) {
            return AssetID<Tag>{ entry->id_ };
        }
        return std::nullopt;
    }

    // Scans all *.meta files under assets_dir (and records paths relative to project_root).
    void scan_meta_files(const std::filesystem::path& assets_dir, const std::filesystem::path& project_root);

    std::string to_yaml() const;
    void load_from_yaml(std::string_view yaml_text);
    bool load_from_provider(const resource::ResourceProvider& resources,
                            std::string_view logical_path = kDefaultFileName);

    static std::string normalize_path(std::string_view path);

private:
    std::unordered_map<std::string, AssetRegistryEntry>   path_to_entry_;
    std::unordered_map<std::uint64_t, AssetRegistryEntry> id_to_entry_;
};

} // namespace vulcal::asset
