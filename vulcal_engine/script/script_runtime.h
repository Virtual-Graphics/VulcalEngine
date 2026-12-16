#pragma once

#include "scene/scene.h"
#include "script/script_backend.h"

#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace vulcal::audio {
class AudioSystem;
}
namespace vulcal::resource {
class ResourceProvider;
}

namespace vulcal::script {

class ScriptRuntime {
public:
    // The schema is shared by all scripts and must outlive the runtime.
    explicit ScriptRuntime(const scene::SceneSchema& schema = scene::scene_schema());
    ScriptRuntime(const scene::SceneSchema&&) = delete;
    ~ScriptRuntime();
    ScriptRuntime(const ScriptRuntime&)            = delete;
    ScriptRuntime& operator=(const ScriptRuntime&) = delete;

    void register_backend(std::unique_ptr<ScriptBackend> backend);
    void set_audio_system(audio::AudioSystem* audio) noexcept { audio_ = audio; }
    void start(scene::Scene& scene, const std::filesystem::path& project_root);
    void start(scene::Scene& scene, const resource::ResourceProvider& resources);
    void update(float delta_time);
    void stop();
    bool running() const { return scene_ != nullptr; }

private:
    struct Entry {
        scene::Entity entity;
        std::unique_ptr<ScriptInstance> instance;
        std::string entity_id;
        std::string script_path;
        bool active = true;
    };

    const scene::SceneSchema& schema_;
    std::unordered_map<std::string, std::unique_ptr<ScriptBackend>> backends_;
    std::vector<Entry> entries_;
    scene::Scene* scene_       = nullptr;
    audio::AudioSystem* audio_ = nullptr;
};

} // namespace vulcal::script
