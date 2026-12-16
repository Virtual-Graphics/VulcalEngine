#include "audio/audio_engine.h"

#include "base/logger.h"

#include <algorithm>
#include <utility>

namespace vulcal::audio {
namespace {

void apply_voice_params(ma_sound& sound, const AudioPlayParams& params) {
    ma_sound_set_volume(&sound, std::max(params.volume_, 0.0f));
    ma_sound_set_pitch(&sound, std::clamp(params.pitch_, 0.1f, 4.0f));
    ma_sound_set_looping(&sound, params.loop_ ? MA_TRUE : MA_FALSE);
    ma_sound_set_spatialization_enabled(&sound, params.spatial_ ? MA_TRUE : MA_FALSE);
    if (params.spatial_) {
        ma_sound_set_position(&sound, params.position_.x, params.position_.y, params.position_.z);
        ma_sound_set_attenuation_model(&sound, ma_attenuation_model_inverse);
        ma_sound_set_min_distance(&sound, std::max(params.min_distance_, 0.01f));
        ma_sound_set_max_distance(&sound, std::max(params.max_distance_, params.min_distance_ + 0.01f));
        ma_sound_set_rolloff(&sound, std::max(params.rolloff_, 0.0f));
    }
}

} // namespace

AudioVoice::~AudioVoice() {
    if (sound_init_) {
        ma_sound_uninit(&sound_);
    }
    if (decoder_init_) {
        ma_decoder_uninit(&decoder_);
    }
}

AudioEngine::AudioEngine(bool headless) {
    ma_engine_config config = ma_engine_config_init();
    if (headless) {
        config.noDevice   = MA_TRUE;
        config.channels   = 2;
        config.sampleRate = 48000;
        if (ma_engine_init(&config, &engine_) == MA_SUCCESS) {
            initialized_ = true;
            headless_    = true;
        }
    } else {
        if (ma_engine_init(&config, &engine_) == MA_SUCCESS) {
            initialized_ = true;
            headless_    = false;
            base::log::info("[audio] AudioEngine initialized ({} ch, {} Hz)",
                            ma_engine_get_channels(&engine_),
                            ma_engine_get_sample_rate(&engine_));
        } else {
            base::log::warn("[audio] No audio playback device available; falling back to headless mode");
            config.noDevice   = MA_TRUE;
            config.channels   = 2;
            config.sampleRate = 48000;
            if (ma_engine_init(&config, &engine_) == MA_SUCCESS) {
                initialized_ = true;
                headless_    = true;
            } else {
                base::log::error("[audio] Failed to initialize miniaudio engine");
            }
        }
    }

    if (initialized_) {
        if (ma_sound_group_init(&engine_, 0, nullptr, &music_group_) == MA_SUCCESS &&
            ma_sound_group_init(&engine_, 0, nullptr, &sfx_group_) == MA_SUCCESS) {
            groups_init_ = true;
        }
        ma_engine_listener_set_world_up(&engine_, 0, 0.0f, 1.0f, 0.0f);
    }
}

AudioEngine::~AudioEngine() {
    voices_.clear();
    if (groups_init_) {
        ma_sound_group_uninit(&sfx_group_);
        ma_sound_group_uninit(&music_group_);
    }
    if (initialized_) {
        ma_engine_uninit(&engine_);
    }
}

ma_sound_group* AudioEngine::group_for(AudioBus bus) noexcept {
    if (!groups_init_) return nullptr;
    switch (bus) {
        case AudioBus::Music: return &music_group_;
        case AudioBus::SFX:   return &sfx_group_;
        case AudioBus::Master:
        default:              return nullptr;
    }
}

void AudioEngine::set_bus_volume(AudioBus bus, float volume) {
    const float clamped = std::max(volume, 0.0f);
    bus_volumes_[static_cast<std::size_t>(bus)] = clamped;
    if (!initialized_) return;

    switch (bus) {
        case AudioBus::Master:
            ma_engine_set_volume(&engine_, clamped);
            break;
        case AudioBus::Music:
            if (groups_init_) ma_sound_group_set_volume(&music_group_, clamped);
            break;
        case AudioBus::SFX:
            if (groups_init_) ma_sound_group_set_volume(&sfx_group_, clamped);
            break;
    }
}

float AudioEngine::bus_volume(AudioBus bus) const noexcept {
    return bus_volumes_[static_cast<std::size_t>(bus)];
}

void AudioEngine::set_listener(const glm::vec3& position, const glm::vec3& forward, const glm::vec3& up) {
    if (!initialized_) return;
    ma_engine_listener_set_position(&engine_, 0, position.x, position.y, position.z);
    ma_engine_listener_set_direction(&engine_, 0, forward.x, forward.y, forward.z);
    ma_engine_listener_set_world_up(&engine_, 0, up.x, up.y, up.z);
}

AudioVoiceID AudioEngine::play(std::shared_ptr<const asset::AudioData> audio, const AudioPlayParams& params) {
    if (!initialized_ || !audio || audio->encoded_bytes_.empty()) {
        return kInvalidVoiceID;
    }

    auto voice       = std::make_unique<AudioVoice>();
    voice->asset_    = std::move(audio);
    voice->one_shot_ = params.one_shot_;

    ma_decoder_config dec_cfg = ma_decoder_config_init(
        ma_format_f32,
        ma_engine_get_channels(&engine_),
        ma_engine_get_sample_rate(&engine_));

    if (ma_decoder_init_memory(voice->asset_->encoded_bytes_.data(), voice->asset_->encoded_bytes_.size(),
                               &dec_cfg, &voice->decoder_) != MA_SUCCESS) {
        base::log::error("[audio] Failed to decode audio asset ({} bytes)", voice->asset_->encoded_bytes_.size());
        return kInvalidVoiceID;
    }
    voice->decoder_init_ = true;

    const ma_uint32 flags = params.spatial_ ? 0u : MA_SOUND_FLAG_NO_SPATIALIZATION;
    if (ma_sound_init_from_data_source(&engine_, &voice->decoder_, flags,
                                       group_for(params.bus_), &voice->sound_) != MA_SUCCESS) {
        base::log::error("[audio] Failed to initialize sound voice");
        return kInvalidVoiceID;
    }
    voice->sound_init_ = true;

    apply_voice_params(voice->sound_, params);
    if (ma_sound_start(&voice->sound_) != MA_SUCCESS) {
        base::log::error("[audio] Failed to start sound voice");
        return kInvalidVoiceID;
    }

    const AudioVoiceID id = next_id_++;
    voices_.emplace(id, std::move(voice));
    return id;
}

void AudioEngine::update_voice(AudioVoiceID id, const AudioPlayParams& params) {
    const auto it = voices_.find(id);
    if (it == voices_.end() || !it->second->sound_init_) return;
    apply_voice_params(it->second->sound_, params);
}

void AudioEngine::stop(AudioVoiceID id) {
    voices_.erase(id);
}

void AudioEngine::stop_all() {
    voices_.clear();
}

bool AudioEngine::is_playing(AudioVoiceID id) const {
    const auto it = voices_.find(id);
    if (it == voices_.end() || !it->second->sound_init_) return false;
    return ma_sound_is_playing(&it->second->sound_) == MA_TRUE;
}

void AudioEngine::gc_finished() {
    for (auto it = voices_.begin(); it != voices_.end();) {
        const auto& v = *it->second;
        if (v.one_shot_ && v.sound_init_ && ma_sound_at_end(&v.sound_) == MA_TRUE) {
            it = voices_.erase(it);
        } else {
            ++it;
        }
    }
}

} // namespace vulcal::audio
