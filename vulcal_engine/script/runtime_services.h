#pragma once

#include <functional>
#include <memory>
#include <string>

namespace vulcal::asset {
class AssetManager;
class AssetRegistry;
}
namespace vulcal::audio {
class AudioSystem;
}
namespace vulcal::engine {
class GameState;
}
namespace vulcal::physics {
class PhysicsSystem2D;
class PhysicsSystem3D;
}
namespace vulcal::resource {
class ResourceProvider;
}

namespace vulcal::script {

// Non-owning service bundle injected into ScriptRuntime and script instances.
// Keeps scripts decoupled from global singletons so multiple worlds can coexist.
struct RuntimeServices {
    audio::AudioSystem*                        audio          = nullptr;
    physics::PhysicsSystem2D*                  physics2d      = nullptr;
    physics::PhysicsSystem3D*                  physics3d      = nullptr;
    asset::AssetManager*                       assets         = nullptr;
    const asset::AssetRegistry*                asset_registry = nullptr;
    const resource::ResourceProvider*          resources      = nullptr;
    engine::GameState*                         game_state     = nullptr;
    std::function<void(const std::string&)>    request_scene_load;
    std::function<void()>                      request_scene_reload;
};

} // namespace vulcal::script
