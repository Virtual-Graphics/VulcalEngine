#include "vulcal_player/player_layer.h"

#include "asset/gpu_resource_registry.h"
#include "base/logger.h"
#include "base/path_utils.h"
#include "engine/application.h"
#include "render/renderer.h"
#include "resource/pak_provider.h"
#include "scene/scene_serializer.h"

namespace vulcal::player {

PlayerLayer::PlayerLayer(std::filesystem::path pak_file)
        : engine::Layer("PlayerLayer"),
          pak_file_(std::move(pak_file)) {}

PlayerLayer::~PlayerLayer() { on_detach(); }

void PlayerLayer::on_attach() {
    resources_ = std::make_shared<resource::PakProvider>(pak_file_);
    manifest_  = load_manifest(*resources_);
    scene_     = scene::SceneSerializer::deserialize(*resources_, manifest_.open_scene, schema_);
    assets_.set_provider(resources_, ".vulcal_engine");
    renderer_      = std::make_unique<vulchovy::render::Renderer>(application().get_graphics_device());
    gpu_resources_ = std::make_unique<asset::GPUResourceRegistry>(assets_, *renderer_);
    extractor_     = std::make_unique<scene::SceneExtractor>(*gpu_resources_);
    audio_engine_      = std::make_unique<audio::AudioEngine>();
    audio_system_      = std::make_unique<audio::AudioSystem>(*audio_engine_, assets_);
    physics_system_2d_ = std::make_unique<physics::PhysicsSystem2D>();
    physics_system_3d_ = std::make_unique<physics::PhysicsSystem3D>();
    scripts_.set_audio_system(audio_system_.get());
    scripts_.set_physics_system_2d(physics_system_2d_.get());
    scripts_.set_physics_system_3d(physics_system_3d_.get());
    physics_system_2d_->start(*scene_);
    physics_system_3d_->start(*scene_);
    audio_system_->start(*scene_);
    scripts_.start(*scene_, *resources_);
    base::log::info("[player] Loaded game '{}' from {}", manifest_.name, base::path_to_utf8(pak_file_));
}

void PlayerLayer::on_detach() {
    scripts_.stop();
    scripts_.set_physics_system_3d(nullptr);
    scripts_.set_physics_system_2d(nullptr);
    scripts_.set_audio_system(nullptr);
    if (physics_system_3d_) physics_system_3d_->stop();
    physics_system_3d_.reset();
    if (physics_system_2d_) physics_system_2d_->stop();
    physics_system_2d_.reset();
    if (audio_system_) audio_system_->stop();
    audio_system_.reset();
    audio_engine_.reset();
    extractor_.reset();
    gpu_resources_.reset();
    renderer_.reset();
    assets_.clear();
    scene_.reset();
    resources_.reset();
}

void PlayerLayer::on_update(base::Timestep timestep) {
    scripts_.update(timestep.get_seconds());
    if (physics_system_2d_ && scene_) {
        physics_system_2d_->update(*scene_, timestep.get_seconds());
    }
    if (physics_system_3d_ && scene_) {
        physics_system_3d_->update(*scene_, timestep.get_seconds());
    }
    if (audio_system_ && scene_) {
        audio_system_->update(*scene_);
    }
}

void PlayerLayer::on_render() {
    if (!scene_ || !renderer_ || !extractor_) {
        return;
    }

    const auto& window = application().get_window();
    if (window.width() == 0 || window.height() == 0) {
        return;
    }

    const auto aspect = static_cast<float>(window.width()) / static_cast<float>(window.height());
    vulcal::scene::SceneExtractor::Options options;
    options.aspect_          = aspect;
    options.viewport_width_  = window.width();
    options.viewport_height_ = window.height();
    renderer_->begin_frame();
    try {
        renderer_->render(extractor_->extract(*scene_, options), window.width(), window.height());
    } catch (...) {
        renderer_->abort_frame();
        throw;
    }
    renderer_->end_frame();
}

} // namespace vulcal::player
