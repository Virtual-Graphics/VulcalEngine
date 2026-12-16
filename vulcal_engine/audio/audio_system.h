#pragma once

#include "asset/asset_id.h"
#include "audio/audio_engine.h"

#include <entt/entt.hpp>
#include <unordered_map>

namespace vulcal::asset {
class AssetManager;
}

namespace vulcal::scene {
class Entity;
class Scene;
}

namespace vulcal::audio {

// Bridges ECS AudioListenerComponent / AudioSourceComponent with AudioEngine.
class AudioSystem {
public:
    AudioSystem(AudioEngine& engine, asset::AssetManager& assets);
    ~AudioSystem();
    AudioSystem(const AudioSystem&)            = delete;
    AudioSystem& operator=(const AudioSystem&) = delete;

    void start(scene::Scene& scene);
    void update(scene::Scene& scene);
    void stop();

    AudioVoiceID play_entity(scene::Scene& scene, scene::Entity entity);
    void stop_entity(scene::Entity entity);
    bool is_entity_playing(scene::Entity entity) const;
    AudioVoiceID play_one_shot(asset::AudioAssetID id, const AudioPlayParams& params = {});

    AudioEngine& engine() noexcept { return engine_; }
    const AudioEngine& engine() const noexcept { return engine_; }
    std::size_t active_source_count() const noexcept { return entity_voices_.size(); }

private:
    void sync_listener(const scene::Scene& scene);

    AudioEngine& engine_;
    asset::AssetManager& assets_;
    std::unordered_map<entt::entity, AudioVoiceID> entity_voices_;
};

} // namespace vulcal::audio
