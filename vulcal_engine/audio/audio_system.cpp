#include "audio/audio_system.h"

#include "asset/asset_manager.h"
#include "scene/components.h"
#include "scene/entity.h"
#include "scene/scene.h"

#include <glm/glm.hpp>

namespace vulcal::audio {
namespace {

AudioPlayParams make_play_params(const scene::AudioSourceComponent& src, const glm::mat4& world) {
    return AudioPlayParams{
        .bus_          = src.bus_,
        .volume_       = src.volume_,
        .pitch_        = src.pitch_,
        .loop_         = src.loop_,
        .spatial_      = src.spatial_,
        .one_shot_     = false,
        .position_     = glm::vec3(world[3]),
        .min_distance_ = src.min_distance_,
        .max_distance_ = src.max_distance_,
        .rolloff_      = src.rolloff_,
    };
}

} // namespace

AudioSystem::AudioSystem(AudioEngine& engine, asset::AssetManager& assets)
        : engine_(engine),
          assets_(assets) {}

AudioSystem::~AudioSystem() { stop(); }

void AudioSystem::sync_listener(const scene::Scene& scene) {
    const auto& reg = scene.registry();
    entt::entity listener_entity = entt::null;

    // Prefer an active AudioListenerComponent.
    for (const auto entity : reg.view<const scene::AudioListenerComponent>()) {
        if (reg.get<const scene::AudioListenerComponent>(entity).active_) {
            listener_entity = entity;
            break;
        }
    }

    // Fall back to the primary CameraComponent entity if no explicit listener is active.
    if (listener_entity == entt::null) {
        for (const auto entity : reg.view<const scene::CameraComponent>()) {
            if (reg.get<const scene::CameraComponent>(entity).primary_) {
                listener_entity = entity;
                break;
            }
        }
    }

    if (listener_entity == entt::null) {
        return;
    }

    const glm::mat4 world = scene.world_transform(listener_entity);
    const glm::vec3 pos   = glm::vec3(world[3]);
    glm::vec3 forward     = -glm::vec3(world[2]); // OpenGL local -Z forward
    glm::vec3 up          = glm::vec3(world[1]);
    if (glm::dot(forward, forward) > 1e-8f) {
        forward = glm::normalize(forward);
    } else {
        forward = glm::vec3{ 0.0f, 0.0f, -1.0f };
    }
    if (glm::dot(up, up) > 1e-8f) {
        up = glm::normalize(up);
    } else {
        up = glm::vec3{ 0.0f, 1.0f, 0.0f };
    }
    engine_.set_listener(pos, forward, up);
}

void AudioSystem::start(scene::Scene& scene) {
    stop();
    sync_listener(scene);

    const auto& reg = scene.registry();
    for (const auto entity : reg.view<const scene::AudioSourceComponent>()) {
        const auto& src = reg.get<const scene::AudioSourceComponent>(entity);
        if (!src.play_on_start_ || src.audio_asset_id_.is_nil()) {
            continue;
        }
        play_entity(scene, scene::Entity{ entity, scene });
    }
}

void AudioSystem::update(scene::Scene& scene) {
    engine_.gc_finished();
    sync_listener(scene);

    const auto& reg = scene.registry();
    for (auto it = entity_voices_.begin(); it != entity_voices_.end();) {
        const entt::entity handle = it->first;
        const AudioVoiceID voice  = it->second;
        if (!reg.valid(handle) || !reg.all_of<scene::AudioSourceComponent>(handle)) {
            engine_.stop(voice);
            it = entity_voices_.erase(it);
            continue;
        }
        if (!engine_.is_playing(voice)) {
            engine_.stop(voice);
            it = entity_voices_.erase(it);
            continue;
        }
        const auto& src = reg.get<const scene::AudioSourceComponent>(handle);
        engine_.update_voice(voice, make_play_params(src, scene.world_transform(handle)));
        ++it;
    }
}

void AudioSystem::stop() {
    for (const auto& [entity, voice] : entity_voices_) {
        engine_.stop(voice);
    }
    entity_voices_.clear();
    engine_.stop_all();
}

AudioVoiceID AudioSystem::play_entity(scene::Scene& scene, scene::Entity entity) {
    if (!entity.valid() || !entity.has_component<scene::AudioSourceComponent>()) {
        return kInvalidVoiceID;
    }
    stop_entity(entity);

    const auto& src = entity.get_component<scene::AudioSourceComponent>();
    if (src.audio_asset_id_.is_nil()) {
        return kInvalidVoiceID;
    }
    auto data = assets_.load_audio(src.audio_asset_id_);
    if (!data) {
        return kInvalidVoiceID;
    }
    const AudioVoiceID voice = engine_.play(std::move(data), make_play_params(src, scene.world_transform(entity)));
    if (voice != kInvalidVoiceID) {
        entity_voices_[entity.handle()] = voice;
    }
    return voice;
}

void AudioSystem::stop_entity(scene::Entity entity) {
    if (!entity.valid()) return;
    if (const auto it = entity_voices_.find(entity.handle()); it != entity_voices_.end()) {
        engine_.stop(it->second);
        entity_voices_.erase(it);
    }
}

bool AudioSystem::is_entity_playing(scene::Entity entity) const {
    if (!entity.valid()) return false;
    const auto it = entity_voices_.find(entity.handle());
    return it != entity_voices_.end() && engine_.is_playing(it->second);
}

AudioVoiceID AudioSystem::play_one_shot(asset::AudioAssetID id, const AudioPlayParams& params) {
    if (id.is_nil()) return kInvalidVoiceID;
    auto data = assets_.load_audio(id);
    if (!data) return kInvalidVoiceID;
    AudioPlayParams p = params;
    p.loop_           = false;
    p.one_shot_       = true;
    return engine_.play(std::move(data), p);
}

} // namespace vulcal::audio
