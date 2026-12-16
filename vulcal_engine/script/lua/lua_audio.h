#pragma once

#include <sol/sol.hpp>

namespace vulcal::audio {
class AudioSystem;
}
namespace vulcal::scene {
class Scene;
}

namespace vulcal::script::lua {

void bind_audio(sol::state& lua, scene::Scene& scene, audio::AudioSystem* audio);

} // namespace vulcal::script::lua
