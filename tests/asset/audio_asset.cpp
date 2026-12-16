#include "asset/asset_manager.h"
#include "asset/res/audio_asset.h"
#include "audio/audio_engine.h"
#include "audio/audio_system.h"
#include "base/uuid.h"
#include "scene/components.h"
#include "scene/scene.h"
#include "script/script_runtime.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <vector>

namespace {

class TemporaryDirectory {
public:
    TemporaryDirectory()
            : path_(std::filesystem::temp_directory_path() / ("vulcal_audio_test_" + base::UUID::generate().to_string())) {
        std::filesystem::create_directories(path_);
    }
    ~TemporaryDirectory() {
        std::error_code ec;
        std::filesystem::remove_all(path_, ec);
    }
    const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_;
};

std::vector<std::uint8_t> make_pcm16_wav(std::uint32_t sample_rate = 44100, std::uint32_t num_samples = 4410) {
    const std::uint16_t channels        = 1;
    const std::uint16_t bits_per_sample = 16;
    const std::uint32_t byte_rate       = sample_rate * channels * (bits_per_sample / 8);
    const std::uint16_t block_align     = channels * (bits_per_sample / 8);
    const std::uint32_t data_size       = num_samples * block_align;
    const std::uint32_t riff_size       = 36u + data_size;

    std::vector<std::uint8_t> buf(44u + data_size, 0);
    auto write_u16 = [&](std::size_t off, std::uint16_t v) { std::memcpy(buf.data() + off, &v, 2); };
    auto write_u32 = [&](std::size_t off, std::uint32_t v) { std::memcpy(buf.data() + off, &v, 4); };

    std::memcpy(buf.data() + 0, "RIFF", 4);
    write_u32(4, riff_size);
    std::memcpy(buf.data() + 8, "WAVE", 4);
    std::memcpy(buf.data() + 12, "fmt ", 4);
    write_u32(16, 16u);
    write_u16(20, 1u); // PCM
    write_u16(22, channels);
    write_u32(24, sample_rate);
    write_u32(28, byte_rate);
    write_u16(32, block_align);
    write_u16(34, bits_per_sample);
    std::memcpy(buf.data() + 36, "data", 4);
    write_u32(40, data_size);

    for (std::uint32_t i = 0; i < num_samples; ++i) {
        const double t     = static_cast<double>(i) / static_cast<double>(sample_rate);
        const auto sample  = static_cast<std::int16_t>(std::sin(2.0 * 3.14159265 * 440.0 * t) * 16000.0);
        std::memcpy(buf.data() + 44u + i * 2u, &sample, 2);
    }
    return buf;
}

TEST(AudioAsset, RoundTripsEncodedAudioAndRejectsInvalidData) {
    TemporaryDirectory dir;
    const auto path = dir.path() / "beep.vaudio";

    vulcal::asset::AudioData audio;
    audio.format_        = vulcal::asset::AudioFormat::Wav;
    audio.stream_        = true;
    audio.encoded_bytes_ = make_pcm16_wav(8000, 64);

    vulcal::asset::AudioAsset::write(path, audio);
    const auto loaded = vulcal::asset::AudioAsset::read(path);
    EXPECT_EQ(loaded.format_, vulcal::asset::AudioFormat::Wav);
    EXPECT_TRUE(loaded.stream_);
    EXPECT_EQ(loaded.encoded_bytes_, audio.encoded_bytes_);

    // Empty payload must be rejected.
    vulcal::asset::AudioData empty;
    EXPECT_THROW(vulcal::asset::AudioAsset::write(path, empty), std::invalid_argument);

    // Truncated file must be rejected.
    const auto size = std::filesystem::file_size(path);
    std::filesystem::resize_file(path, size - 1);
    EXPECT_THROW(vulcal::asset::AudioAsset::read(path), std::runtime_error);
}

TEST(AudioEngine, HeadlessPlaybackBusesAndVoiceLifecycle) {
    vulcal::audio::AudioEngine engine(/*headless=*/true);
    ASSERT_TRUE(engine.is_initialized());
    ASSERT_TRUE(engine.is_headless());

    engine.set_bus_volume(vulcal::audio::AudioBus::Master, 0.8f);
    engine.set_bus_volume(vulcal::audio::AudioBus::Music, 0.5f);
    engine.set_bus_volume(vulcal::audio::AudioBus::SFX, 0.9f);
    EXPECT_FLOAT_EQ(engine.bus_volume(vulcal::audio::AudioBus::Master), 0.8f);
    EXPECT_FLOAT_EQ(engine.bus_volume(vulcal::audio::AudioBus::Music), 0.5f);
    EXPECT_FLOAT_EQ(engine.bus_volume(vulcal::audio::AudioBus::SFX), 0.9f);

    auto wav           = std::make_shared<vulcal::asset::AudioData>();
    wav->format_       = vulcal::asset::AudioFormat::Wav;
    wav->encoded_bytes_ = make_pcm16_wav();

    const auto voice = engine.play(wav, {
        .bus_     = vulcal::audio::AudioBus::SFX,
        .volume_  = 0.75f,
        .pitch_   = 1.1f,
        .loop_    = true,
        .spatial_ = true,
        .position_ = { 3.0f, 1.0f, -2.0f },
    });
    ASSERT_NE(voice, vulcal::audio::kInvalidVoiceID);
    EXPECT_TRUE(engine.is_playing(voice));
    EXPECT_EQ(engine.active_voice_count(), 1u);

    engine.set_listener({ 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, -1.0f }, { 0.0f, 1.0f, 0.0f });
    engine.update_voice(voice, { .spatial_ = true, .position_ = { 5.0f, 0.0f, -4.0f } });
    EXPECT_TRUE(engine.is_playing(voice));

    engine.stop(voice);
    EXPECT_FALSE(engine.is_playing(voice));
    EXPECT_EQ(engine.active_voice_count(), 0u);
}

TEST(AudioSystem, StartsUpdatesAndStopsSceneAudioSources) {
    vulcal::audio::AudioEngine engine(/*headless=*/true);
    vulcal::asset::AssetManager assets;
    vulcal::audio::AudioSystem system(engine, assets);

    vulcal::asset::AudioData wav;
    wav.format_        = vulcal::asset::AudioFormat::Wav;
    wav.encoded_bytes_ = make_pcm16_wav();
    const auto audio_id = assets.add_audio(std::move(wav));

    vulcal::scene::Scene scene;
    auto rig = scene.create_entity("Rig");
    rig.get_component<vulcal::scene::TransformComponent>().translation_ = { 10.0f, 0.0f, 0.0f };

    auto listener = scene.create_entity("Listener");
    listener.add_component<vulcal::scene::AudioListenerComponent>();

    auto emitter = scene.create_entity("Emitter");
    scene.set_parent(emitter, rig);
    auto& src          = emitter.add_component<vulcal::scene::AudioSourceComponent>();
    src.audio_asset_id_ = audio_id;
    src.loop_           = true;
    src.play_on_start_  = true;
    src.spatial_        = true;

    system.start(scene);
    EXPECT_TRUE(system.is_entity_playing(emitter));
    EXPECT_EQ(system.active_source_count(), 1u);

    system.update(scene);
    EXPECT_TRUE(system.is_entity_playing(emitter));

    system.stop();
    EXPECT_FALSE(system.is_entity_playing(emitter));
    EXPECT_EQ(system.active_source_count(), 0u);
}

TEST(AudioLuaApi, ScriptsCanPlayEntityAudioOneShotsAndControlBuses) {
    TemporaryDirectory project;
    std::filesystem::create_directories(project.path() / "assets");

    vulcal::audio::AudioEngine engine(/*headless=*/true);
    vulcal::asset::AssetManager assets;
    vulcal::audio::AudioSystem audio_system(engine, assets);

    vulcal::asset::AudioData wav;
    wav.format_        = vulcal::asset::AudioFormat::Wav;
    wav.encoded_bytes_ = make_pcm16_wav();
    const auto audio_id = assets.add_audio(std::move(wav));

    {
        std::ofstream script(project.path() / "assets/audio_test.lua");
        script << "function on_create()\n"
               << "  Audio.set_bus_volume('music', 0.4)\n"
               << "  assert(math.abs(Audio.get_bus_volume('music') - 0.4) < 0.001)\n"
               << "  local src = entity:add_audio_source('" << audio_id.to_string() << "')\n"
               << "  src.loop = true\n"
               << "  src.volume = 0.6\n"
               << "  assert(entity:play_audio())\n"
               << "  assert(entity:is_audio_playing())\n"
               << "  assert(Audio.is_playing(entity))\n"
               << "  local one_shot = Audio.play_one_shot('" << audio_id.to_string() << "', 0.8, 1.2, 1.0, 2.0, 3.0)\n"
               << "  assert(one_shot ~= 0)\n"
               << "  assert(Audio.active_voices() == 2)\n"
               << "  Audio.stop_voice(one_shot)\n"
               << "  assert(Audio.active_voices() == 1)\n"
               << "end\n"
               << "function on_update(dt)\n"
               << "  entity:stop_audio()\n"
               << "  assert(not entity:is_audio_playing())\n"
               << "  assert(Audio.active_voices() == 0)\n"
               << "end\n";
    }

    vulcal::scene::Scene scene;
    auto speaker = scene.create_entity("Speaker");
    speaker.add_component<vulcal::scene::ScriptComponent>().script_path_ = "assets/audio_test.lua";

    vulcal::script::ScriptRuntime scripts;
    scripts.set_audio_system(&audio_system);
    scripts.start(scene, project.path());

    EXPECT_FLOAT_EQ(engine.bus_volume(vulcal::audio::AudioBus::Music), 0.4f);
    EXPECT_TRUE(audio_system.is_entity_playing(speaker));
    EXPECT_EQ(engine.active_voice_count(), 1u);

    scripts.update(1.0f / 60.0f);
    EXPECT_FALSE(audio_system.is_entity_playing(speaker));
    EXPECT_EQ(engine.active_voice_count(), 0u);

    scripts.stop();
}

} // namespace
