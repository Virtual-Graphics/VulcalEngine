#pragma once

#include "asset/asset_manager.h"
#include "asset/asset_registry.h"
#include "audio/audio_engine.h"
#include "engine/layer.h"
#include "engine/world_runtime.h"
#include "player_runtime.h"
#include "scene/scene_extractor.h"
#include "scene/scene_schema.h"

#include <filesystem>
#include <memory>

namespace vulcal::asset {
class GPUResourceRegistry;
}
namespace vulchovy::render {
class Renderer;
}
namespace vulcal::resource {
class PakProvider;
}

namespace vulcal::player {

class PlayerLayer final : public ::engine::Layer {
public:
    explicit PlayerLayer(std::filesystem::path pak_file);
    ~PlayerLayer() override;
    // Register project components before attaching the layer.
    scene::SceneSchema& schema() { return schema_; }
    void on_attach() override;
    void on_detach() override;
    void on_update(base::Timestep timestep) override;
    void on_render() override;

private:
    std::filesystem::path pak_file_;
    std::shared_ptr<resource::PakProvider> resources_;
    Manifest manifest_;
    scene::SceneSchema schema_;
    std::unique_ptr<scene::Scene> scene_;
    asset::AssetManager assets_;
    asset::AssetRegistry asset_registry_;
    std::unique_ptr<vulchovy::render::Renderer> renderer_;
    std::unique_ptr<asset::GPUResourceRegistry> gpu_resources_;
    std::unique_ptr<scene::SceneExtractor> extractor_;
    std::unique_ptr<audio::AudioEngine> audio_engine_;
    vulcal::engine::WorldRuntime world_runtime_{ schema_ };
};

} // namespace vulcal::player
