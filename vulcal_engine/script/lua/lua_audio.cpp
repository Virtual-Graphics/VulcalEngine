#include "script/lua/lua_audio.h"

#include "asset/asset_id.h"
#include "audio/audio_engine.h"
#include "audio/audio_system.h"
#include "base/uuid.h"
#include "script/lua/lua_entity.h"
#include "script/lua/lua_value.h"

#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace vulcal::script::lua {
namespace {

audio::AudioBus parse_bus(std::string_view name) {
    if (name == "master") return audio::AudioBus::Master;
    if (name == "music")  return audio::AudioBus::Music;
    if (name == "sfx")    return audio::AudioBus::SFX;
    throw std::invalid_argument("Unknown audio bus '" + std::string(name) + "' (expected 'master', 'music', or 'sfx')");
}

} // namespace

void bind_audio(sol::state& lua, scene::Scene& scene, audio::AudioSystem* audio) {
    auto table = lua.create_named_table("Audio");

    table.set_function("play", [&scene, audio](const BoundEntity& target) -> bool {
        if (!audio || !target.valid()) return false;
        return audio->play_entity(scene, target.native_entity()) != audio::kInvalidVoiceID;
    });

    table.set_function("stop", [audio](const BoundEntity& target) {
        if (!audio || !target.valid()) return;
        audio->stop_entity(target.native_entity());
    });

    table.set_function("is_playing", [audio](const BoundEntity& target) -> bool {
        if (!audio || !target.valid()) return false;
        return audio->is_entity_playing(target.native_entity());
    });

    table.set_function("play_one_shot", sol::overload(
        [audio](const std::string& asset_id) -> std::uint64_t {
            if (!audio) return audio::kInvalidVoiceID;
            const asset::AudioAssetID id{ parse_uuid(asset_id) };
            return audio->play_one_shot(id);
        },
        [audio](const std::string& asset_id, float volume) -> std::uint64_t {
            if (!audio) return audio::kInvalidVoiceID;
            const asset::AudioAssetID id{ parse_uuid(asset_id) };
            return audio->play_one_shot(id, { .volume_ = volume });
        },
        [audio](const std::string& asset_id, float volume, float pitch) -> std::uint64_t {
            if (!audio) return audio::kInvalidVoiceID;
            const asset::AudioAssetID id{ parse_uuid(asset_id) };
            return audio->play_one_shot(id, { .volume_ = volume, .pitch_ = pitch });
        },
        [audio](const std::string& asset_id, float volume, float pitch, float x, float y, float z) -> std::uint64_t {
            if (!audio) return audio::kInvalidVoiceID;
            const asset::AudioAssetID id{ parse_uuid(asset_id) };
            return audio->play_one_shot(id, {
                .volume_   = volume,
                .pitch_    = pitch,
                .spatial_  = true,
                .position_ = { x, y, z },
            });
        }
    ));

    table.set_function("stop_voice", [audio](std::uint64_t voice_id) {
        if (!audio) return;
        audio->engine().stop(voice_id);
    });

    table.set_function("stop_all", [audio]() {
        if (!audio) return;
        audio->stop();
    });

    table.set_function("set_bus_volume", [audio](std::string_view bus, float volume) {
        if (!audio) return;
        audio->engine().set_bus_volume(parse_bus(bus), volume);
    });

    table.set_function("get_bus_volume", [audio](std::string_view bus) -> float {
        if (!audio) return 0.0f;
        return audio->engine().bus_volume(parse_bus(bus));
    });

    table.set_function("active_voices", [audio]() -> std::size_t {
        if (!audio) return 0u;
        return audio->engine().active_voice_count();
    });
}

} // namespace vulcal::script::lua
