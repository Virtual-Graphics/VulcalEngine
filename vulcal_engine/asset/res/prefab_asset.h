#pragma once

#include <filesystem>
#include <span>
#include <string>

namespace vulcal::scene {
class Scene;
class SceneSchema;
const SceneSchema& scene_schema();
} // namespace vulcal::scene

namespace vulcal::asset {

struct PrefabData {
    std::string yaml_;

    bool operator==(const PrefabData&) const = default;
};

class PrefabAsset {
public:
    static PrefabData from_scene(const scene::Scene& scene, const scene::SceneSchema& schema = scene::scene_schema());
    static PrefabData read(const std::filesystem::path& path);
    static PrefabData read(std::span<const std::byte> data);
    static void write(const std::filesystem::path& path, const PrefabData& prefab);
};

} // namespace vulcal::asset
