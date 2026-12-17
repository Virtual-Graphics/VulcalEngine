#pragma once

#include "engine/game_state.h"
#include "scene/scene.h"
#include "scene/scene_schema.h"
#include "script/script_runtime.h"

#include <memory>
#include <optional>
#include <string>

namespace vulcal::asset {
class AssetManager;
class AssetRegistry;
}
namespace vulcal::audio {
class AudioEngine;
class AudioSystem;
}
namespace vulcal::physics {
class PhysicsSystem2D;
class PhysicsSystem3D;
}
namespace vulcal::resource {
class ResourceProvider;
}

namespace vulcal::engine {

// Instantiable (non-singleton) runtime container for a playable scene.
// Owns Physics2D/3D, AudioSystem, ScriptRuntime, cross-scene GameState,
// and the deferred scene transition queue. Decoupled from Renderer so
// multiple viewports/preview scenes can coexist cleanly.
class WorldRuntime {
public:
    explicit WorldRuntime(const scene::SceneSchema& schema = scene::scene_schema());
    ~WorldRuntime();
    WorldRuntime(const WorldRuntime&)            = delete;
    WorldRuntime& operator=(const WorldRuntime&) = delete;

    void start(scene::Scene& scene,
               std::shared_ptr<const resource::ResourceProvider> resources,
               asset::AssetManager* assets = nullptr,
               const asset::AssetRegistry* asset_registry = nullptr,
               audio::AudioEngine* audio_engine = nullptr,
               std::string current_scene_path = {});

    void update(scene::Scene& scene, float dt);

    // Stops scripts, physics, and audio in strict reverse order.
    // Preserves GameState when clear_game_state is false (e.g. during scene switches).
    void stop(bool clear_game_state = true);

    void request_load_scene(std::string logical_path);
    void request_reload_scene();
    bool has_pending_scene() const noexcept { return pending_scene_path_.has_value(); }

    // If a scene load was requested during update(), deserializes and starts the new scene
    // while keeping GameState intact. Returns the new Scene on success, or nullptr otherwise.
    // Callers should replace their active scene pointer and reset their viewport temporal history.
    std::unique_ptr<scene::Scene> flush_pending_scene();

    bool running() const noexcept { return running_; }
    const std::string& current_scene_path() const noexcept { return current_scene_path_; }
    GameState& game_state() noexcept { return game_state_; }
    const GameState& game_state() const noexcept { return game_state_; }
    script::ScriptRuntime& scripts() noexcept { return scripts_; }

private:
    const scene::SceneSchema& schema_;
    std::unique_ptr<physics::PhysicsSystem2D> physics2d_;
    std::unique_ptr<physics::PhysicsSystem3D> physics3d_;
    std::unique_ptr<audio::AudioSystem>       audio_;
    script::ScriptRuntime                     scripts_;
    GameState                                 game_state_;

    std::shared_ptr<const resource::ResourceProvider> resources_;
    asset::AssetManager*                              assets_         = nullptr;
    const asset::AssetRegistry*                       asset_registry_ = nullptr;
    audio::AudioEngine*                               audio_engine_   = nullptr;
    std::string                                       current_scene_path_;
    std::optional<std::string>                        pending_scene_path_;
    bool                                              running_        = false;
};

} // namespace vulcal::engine
