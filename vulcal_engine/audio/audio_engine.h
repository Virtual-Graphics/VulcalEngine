#pragma once

#include "asset/res/audio_asset.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <glm/vec3.hpp>
#include <memory>
#include <miniaudio.h>
#include <unordered_map>

namespace vulcal::audio {

enum class AudioBus : std::uint8_t {
    Master = 0,
    Music  = 1,
    SFX    = 2,
};

using AudioVoiceID = std::uint64_t;
inline constexpr AudioVoiceID kInvalidVoiceID = 0;

struct AudioPlayParams {
    AudioBus  bus_          = AudioBus::SFX;
    float     volume_       = 1.0f;
    float     pitch_        = 1.0f;
    bool      loop_         = false;
    bool      spatial_      = false;
    bool      one_shot_     = false;
    glm::vec3 position_{ 0.0f };
    float     min_distance_ = 1.0f;
    float     max_distance_ = 50.0f;
    float     rolloff_      = 1.0f;
};

struct AudioVoice {
    std::shared_ptr<const asset::AudioData> asset_;
    ma_decoder decoder_{};
    ma_sound sound_{};
    bool decoder_init_ = false;
    bool sound_init_   = false;
    bool one_shot_     = false;

    ~AudioVoice();
};

class AudioEngine {
public:
    explicit AudioEngine(bool headless = false);
    ~AudioEngine();
    AudioEngine(const AudioEngine&)            = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    bool is_initialized() const noexcept { return initialized_; }
    bool is_headless() const noexcept { return headless_; }
    ma_engine& native_engine() noexcept { return engine_; }

    void set_bus_volume(AudioBus bus, float volume);
    float bus_volume(AudioBus bus) const noexcept;

    void set_listener(const glm::vec3& position, const glm::vec3& forward, const glm::vec3& up);

    AudioVoiceID play(std::shared_ptr<const asset::AudioData> audio, const AudioPlayParams& params = {});
    void update_voice(AudioVoiceID id, const AudioPlayParams& params);
    void stop(AudioVoiceID id);
    void stop_all();
    bool is_playing(AudioVoiceID id) const;

    // Releases finished one-shot voices. Safe to call every frame.
    void gc_finished();
    std::size_t active_voice_count() const noexcept { return voices_.size(); }

private:
    ma_sound_group* group_for(AudioBus bus) noexcept;

    ma_engine engine_{};
    ma_sound_group music_group_{};
    ma_sound_group sfx_group_{};
    bool initialized_     = false;
    bool headless_        = false;
    bool groups_init_     = false;
    AudioVoiceID next_id_ = 1;
    std::array<float, 3> bus_volumes_{ 1.0f, 1.0f, 1.0f };
    std::unordered_map<AudioVoiceID, std::unique_ptr<AudioVoice>> voices_;
};

} // namespace vulcal::audio
