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
        : ::engine::Layer("PlayerLayer"),
          pak_file_(std::move(pak_file)) {}

PlayerLayer::~PlayerLayer() { on_detach(); }

void PlayerLayer::on_attach() {
    resources_ = std::make_shared<resource::PakProvider>(pak_file_);
    manifest_  = load_manifest(*resources_);
    scene_     = scene::SceneSerializer::deserialize(*resources_, manifest_.open_scene, schema_);
    assets_.set_provider(resources_, ".vulcal_engine");
    asset_registry_.load_from_provider(*resources_);
    renderer_      = std::make_unique<vulchovy::render::Renderer>(application().get_graphics_device());
    gpu_resources_ = std::make_unique<asset::GPUResourceRegistry>(assets_, *renderer_);
    extractor_     = std::make_unique<scene::SceneExtractor>(*gpu_resources_);
    audio_engine_  = std::make_unique<audio::AudioEngine>();
    world_runtime_.start(*scene_, resources_, &assets_, &asset_registry_, audio_engine_.get(), manifest_.open_scene);
    base::log::info("[player] Loaded game '{}' from {}", manifest_.name, base::path_to_utf8(pak_file_));
}

void PlayerLayer::on_detach() {
    world_runtime_.stop(true);
    audio_engine_.reset();
    extractor_.reset();
    gpu_resources_.reset();
    renderer_.reset();
    asset_registry_.clear();
    assets_.clear();
    scene_.reset();
    resources_.reset();
}

void PlayerLayer::on_update(base::Timestep timestep) {
    if (!scene_) return;
    world_runtime_.update(*scene_, timestep.get_seconds());
    if (auto next_scene = world_runtime_.flush_pending_scene()) {
        scene_ = std::move(next_scene);
        if (renderer_) renderer_->reset_temporal_history();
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
