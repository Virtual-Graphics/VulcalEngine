#include "engine/world_runtime.h"

#include "asset/asset_manager.h"
#include "asset/asset_registry.h"
#include "audio/audio_engine.h"
#include "audio/audio_system.h"
#include "base/logger.h"
#include "base/profiler.h"
#include "physics/physics2d/physics_system_2d.h"
#include "physics/physics3d/physics_system_3d.h"
#include "resource/resource_provider.h"
#include "scene/scene_serializer.h"
#include "script/runtime_services.h"

#include <exception>
#include <utility>

namespace vulcal::engine {

WorldRuntime::WorldRuntime(const scene::SceneSchema& schema)
    : schema_(schema),
      scripts_(schema) {}

WorldRuntime::~WorldRuntime() { stop(true); }

void WorldRuntime::start(scene::Scene& scene,
                         std::shared_ptr<const resource::ResourceProvider> resources,
                         asset::AssetManager* assets,
                         const asset::AssetRegistry* asset_registry,
                         audio::AudioEngine* audio_engine,
                         std::string current_scene_path) {
    VULCAL_PROFILE_SCOPE();
    stop(false);

    resources_          = std::move(resources);
    assets_             = assets;
    asset_registry_     = asset_registry;
    audio_engine_       = audio_engine;
    current_scene_path_ = std::move(current_scene_path);
    pending_scene_path_.reset();

    physics2d_ = std::make_unique<physics::PhysicsSystem2D>();
    physics3d_ = std::make_unique<physics::PhysicsSystem3D>();
    if (audio_engine_ && assets_) {
        audio_ = std::make_unique<audio::AudioSystem>(*audio_engine_, *assets_);
    }

    script::RuntimeServices services{
        .audio                = audio_.get(),
        .physics2d            = physics2d_.get(),
        .physics3d            = physics3d_.get(),
        .assets               = assets_,
        .asset_registry       = asset_registry_,
        .resources            = resources_.get(),
        .game_state           = &game_state_,
        .request_scene_load   = [this](const std::string& path) { request_load_scene(path); },
        .request_scene_reload = [this]() { request_reload_scene(); },
    };
    scripts_.set_services(std::move(services));

    try {
        physics2d_->start(scene);
        physics3d_->start(scene);
        if (audio_) audio_->start(scene);
        scripts_.start(scene, resources_);
        running_ = true;
    } catch (...) {
        stop(false);
        throw;
    }
}

void WorldRuntime::update(scene::Scene& scene, float dt) {
    VULCAL_PROFILE_SCOPE();
    if (!running_) return;
    scripts_.update(dt);
    if (physics2d_) physics2d_->update(scene, dt);
    if (physics3d_) physics3d_->update(scene, dt);
    if (audio_) audio_->update(scene);
}

void WorldRuntime::stop(bool clear_game_state) {
    VULCAL_PROFILE_SCOPE();
    scripts_.stop();
    scripts_.set_services({});
    if (physics3d_) {
        physics3d_->stop();
        physics3d_.reset();
    }
    if (physics2d_) {
        physics2d_->stop();
        physics2d_.reset();
    }
    if (audio_) {
        audio_->stop();
        audio_.reset();
    }
    pending_scene_path_.reset();
    running_ = false;
    if (clear_game_state) {
        game_state_.clear();
        resources_.reset();
        assets_         = nullptr;
        asset_registry_ = nullptr;
        audio_engine_   = nullptr;
        current_scene_path_.clear();
    }
}

void WorldRuntime::request_load_scene(std::string logical_path) {
    if (logical_path.empty()) {
        base::log::warn("[runtime] Ignoring empty scene load request");
        return;
    }
    pending_scene_path_ = asset::AssetRegistry::normalize_path(logical_path);
}

void WorldRuntime::request_reload_scene() {
    if (current_scene_path_.empty()) {
        base::log::warn("[runtime] Cannot reload scene: current scene path is unknown");
        return;
    }
    pending_scene_path_ = current_scene_path_;
}

std::unique_ptr<scene::Scene> WorldRuntime::flush_pending_scene() {
    if (!pending_scene_path_ || !resources_) {
        return nullptr;
    }

    const std::string target_path = std::move(*pending_scene_path_);
    pending_scene_path_.reset();

    if (!resources_->contains(target_path)) {
        base::log::error("[runtime] Cannot switch scene: '{}' does not exist", target_path);
        return nullptr;
    }

    std::unique_ptr<scene::Scene> next_scene;
    try {
        next_scene = scene::SceneSerializer::deserialize(*resources_, target_path, schema_);
    } catch (const std::exception& error) {
        base::log::error("[runtime] Failed to deserialize scene '{}': {}", target_path, error.what());
        return nullptr;
    } catch (...) {
        base::log::error("[runtime] Failed to deserialize scene '{}'", target_path);
        return nullptr;
    }

    if (!next_scene) {
        base::log::error("[runtime] Deserialized null scene for '{}'", target_path);
        return nullptr;
    }

    auto resources      = resources_;
    auto* assets        = assets_;
    auto* registry      = asset_registry_;
    auto* audio_engine  = audio_engine_;

    stop(/*clear_game_state=*/false);
    start(*next_scene, std::move(resources), assets, registry, audio_engine, target_path);
    base::log::info("[runtime] Switched active scene to '{}'", target_path);
    return next_scene;
}

} // namespace vulcal::engine
