#include "asset/asset_manager.h"
#include "asset/gpu_resource_registry.h"
#include "asset_import/importers/fbx_asset_importer.h"
#include "asset_import/importers/gltf_asset_importer.h"
#include "asset_import/loaders/obj_loader.h"
#include "base/logger.h"
#include "base/string_utils.h"
#include "base/uuid.h"
#include "common/imgui/imgui_integration.h"
#include "engine/application.h"
#include "engine/layer.h"
#include "render/renderer.h"
#include "render/resources/mesh_data.h"
#include "scene/components.h"
#include "scene/scene.h"
#include "scene/scene_extractor.h"

#include <cmath>
#include <cstddef>
#include <filesystem>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <imgui.h>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

class ModelViewerLayer : public engine::Layer {
public:
    explicit ModelViewerLayer(std::filesystem::path model_path)
            : engine::Layer("ModelViewerLayer"),
              model_path_(std::move(model_path)) {}

    void on_attach() override {
        base::log::debug("[model_viewer] loading {}", model_path_.string());
        model_name_ = model_path_.filename().string();

        renderer_      = std::make_unique<vulchovy::render::Renderer>(application().get_graphics_device());
        gpu_resources_ = std::make_unique<vulcal::asset::GPUResourceRegistry>(assets_, *renderer_);
        extractor_     = std::make_unique<vulcal::scene::SceneExtractor>(*gpu_resources_);
        scene_         = std::make_unique<vulcal::scene::Scene>();

        model_entity_               = scene_->create_entity("Model");
        auto& model_transform       = model_entity_.get_component<vulcal::scene::TransformComponent>();
        const auto ext              = base::lowercase_extension(model_path_);

        if (ext == ".gltf" || ext == ".glb" || ext == ".fbx") {
            temp_lib_ = std::filesystem::temp_directory_path() / ("vulcal_viewer_" + base::UUID::generate().to_string());
            const auto prefab_id = (ext == ".fbx")
                                       ? apps::asset_import::FbxAssetImporter::import(model_path_, model_path_.parent_path(), temp_lib_)
                                       : apps::asset_import::GltfAssetImporter::import(model_path_, model_path_.parent_path(), temp_lib_);
            assets_.set_library(temp_lib_);
            const auto prefab = assets_.load_prefab(prefab_id);
            if (!prefab) throw std::runtime_error("Failed to load imported model prefab");
            scene_->instantiate_prefab(*prefab, model_entity_);
            scene_->each<vulcal::scene::MeshRendererComponent>([&](vulcal::scene::Entity, const auto& mr) {
                if (const auto m = assets_.load_mesh(mr.mesh_asset_id_)) {
                    vertex_count_ += m->vertices_.size();
                    triangle_count_ += m->indices_.size() / 3;
                }
            });
            model_transform.translation_ = glm::vec3{ 0.0f, 0.0f, 0.0f };
        } else {
            auto mesh_data = apps::asset_import::OBJImporter::load_obj(model_path_);
            if (mesh_data.vertices_.empty() || mesh_data.indices_.empty()) {
                throw std::runtime_error("Failed to load model: " + model_path_.string());
            }
            vertex_count_   = mesh_data.vertices_.size();
            triangle_count_ = mesh_data.indices_.size() / 3;

            const auto model_mesh_asset_id = assets_.add_mesh(std::move(mesh_data));
            vulcal::asset::MaterialData material;
            material.base_color_factor_        = glm::vec4{ 0.9f, 0.9f, 0.9f, 1.0f };
            material.metallic_factor_          = 0.0f;
            material.roughness_factor_         = 0.5f;
            const auto model_material_asset_id = assets_.add_material(material);

            model_transform.translation_      = glm::vec3{ 0.0f, -1.0f, 0.0f };
            model_transform.scale_            = glm::vec3{ 15.0f };
            auto& model_renderer              = model_entity_.add_component<vulcal::scene::MeshRendererComponent>();
            model_renderer.mesh_asset_id_     = model_mesh_asset_id;
            model_renderer.material_asset_id_ = model_material_asset_id;
        }

        vulchovy::render::MeshData ground_data;
        const float half      = 20.0f;
        const float y         = -1.05f;
        ground_data.vertices_ = {
            { { -half, y, -half }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f, 1.0f } },
            {  { half, y, -half }, { 0.0f, 1.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 0.0f, 0.0f, 1.0f } },
            {   { half, y, half }, { 0.0f, 1.0f, 0.0f }, { 1.0f, 1.0f }, { 1.0f, 0.0f, 0.0f, 1.0f } },
            {  { -half, y, half }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 1.0f }, { 1.0f, 0.0f, 0.0f, 1.0f } },
        };
        ground_data.indices_            = { 0, 3, 2, 2, 1, 0 };
        const auto ground_mesh_asset_id = assets_.add_mesh(std::move(ground_data));

        vulcal::asset::MaterialData ground_material;
        ground_material.base_color_factor_  = glm::vec4{ 0.55f, 0.57f, 0.6f, 1.0f };
        ground_material.metallic_factor_    = 0.0f;
        ground_material.roughness_factor_   = 0.85f;
        const auto ground_material_asset_id = assets_.add_material(ground_material);

        auto ground_entity                  = scene_->create_entity("Ground");
        auto& ground_renderer               = ground_entity.add_component<vulcal::scene::MeshRendererComponent>();
        ground_renderer.mesh_asset_id_      = ground_mesh_asset_id;
        ground_renderer.material_asset_id_  = ground_material_asset_id;

        environment_entity_                 = scene_->create_entity("Environment");
        auto& environment                   = environment_entity_.add_component<vulcal::scene::EnvironmentComponent>();
        environment.ambient_color_          = glm::vec3{ 0.15f };
        environment.clear_color_            = glm::vec4{ 0.08f, 0.09f, 0.11f, 1.0f };

        light_entity_                       = scene_->create_entity("Directional Light");
        auto& light                         = light_entity_.add_component<vulcal::scene::LightComponent>();
        light_entity_.get_component<vulcal::scene::TransformComponent>().rotation_ =
                glm::quatLookAt(glm::normalize(glm::vec3{ -1.0f }), glm::vec3{ 0.0f, 1.0f, 0.0f });
        light.color_               = glm::vec3{ 1.0f };
        light.intensity_           = 1.0f;
        light.shadow_map_size_     = 2048;
        light.shadow_max_distance_ = 60.0f;

        camera_entity_         = scene_->create_entity("Main Camera");
        auto& camera_transform = camera_entity_.get_component<vulcal::scene::TransformComponent>();
        const glm::vec3 camera_position{ 0.0f, 4.0f, 8.0f };
        const glm::mat4 camera_world =
                glm::inverse(glm::lookAt(camera_position, glm::vec3{ 0.0f, -0.5f, 0.0f }, glm::vec3{ 0.0f, 1.0f, 0.0f }));
        camera_transform.translation_ = glm::vec3{ camera_world[3] };
        camera_transform.rotation_    = glm::normalize(glm::quat_cast(camera_world));

        auto& camera                  = camera_entity_.add_component<vulcal::scene::CameraComponent>();
        camera.primary_               = true;
        camera.perspective_fov_y_     = glm::radians(45.0f);
        camera.perspective_near_      = 0.1f;
        camera.perspective_far_       = 100.0f;

        imgui_ = std::make_unique<apps::ImGuiIntegration>(application().get_window(), application().get_graphics_device(),
                                                          application().get_graphics_api());
        base::log::info("[model_viewer] ready to render {} ({} vertices, {} triangles)", model_path_.string(), vertex_count_,
                        triangle_count_);
    }

    void on_update(base::Timestep dt) override {
        imgui_->begin_frame();
        draw_ui();
        imgui_->end_frame();

        if (rotate_model_) {
            angle_ = std::fmod(angle_ + dt.get_seconds() * rotate_speed_, 360.0f);
        }

        auto& model_transform     = model_entity_.get_component<vulcal::scene::TransformComponent>();
        model_transform.rotation_ = glm::angleAxis(glm::radians(angle_), glm::vec3{ 0.0f, 1.0f, 0.0f });
    }

    void on_detach() override {
        base::log::debug("[model_viewer] releasing scene and resources for {}", model_path_.string());
        imgui_.reset();
        scene_.reset();
        extractor_.reset();
        gpu_resources_.reset();
        assets_.clear();
        renderer_.reset();
        if (!temp_lib_.empty()) {
            std::error_code ec;
            std::filesystem::remove_all(temp_lib_, ec);
            temp_lib_.clear();
        }
    }

    void on_render() override {
        const auto& window = application().get_window();
        if (window.width() == 0 || window.height() == 0) return;

        vulcal::scene::SceneExtractor::Options options;
        options.aspect_ = static_cast<float>(window.width()) / static_cast<float>(window.height());
        renderer_->begin_frame();
        try {
            renderer_->execute_graph([&](vulchovy::render::fg::FrameGraph& fg, vulchovy::render::fg::Blackboard& bb) {
                const auto bb_handles = fg.import_backbuffer("Window", window.width(), window.height());
                bb.add<vulchovy::render::MainTargetData>(vulchovy::render::MainTargetData{
                    .color  = bb_handles.color,
                    .depth  = bb_handles.depth,
                    .width  = window.width(),
                    .height = window.height(),
                });
                renderer_->add_scene_passes(fg, bb, extractor_->extract(*scene_, options));
                imgui_->add_to_graph(fg, bb_handles.color, {}, vulchovy::rhi::LoadOp::Load);
            });
        } catch (...) {
            renderer_->abort_frame();
            throw;
        }
        renderer_->end_frame();
    }

private:
    void draw_ui() {
        ImGui::SetNextWindowPos(ImVec2{ 16.0f, 16.0f }, ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize(ImVec2{ 340.0f, 0.0f }, ImGuiCond_FirstUseEver);
        if (ImGui::Begin("Model Viewer", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            const float fps = ImGui::GetIO().Framerate;
            ImGui::Text("%.1f FPS | %.2f ms/frame", fps, fps > 0.0f ? 1000.0f / fps : 0.0f);
            ImGui::TextDisabled("Whole-frame interval");
            ImGui::Text("Model: %s", model_name_.c_str());
            ImGui::Text("Vertices: %zu | Triangles: %zu", vertex_count_, triangle_count_);

            ImGui::SeparatorText("Model");
            ImGui::Checkbox("Auto rotate", &rotate_model_);
            ImGui::SliderFloat("Speed (deg/s)", &rotate_speed_, 0.0f, 180.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);

            auto& light = light_entity_.get_component<vulcal::scene::LightComponent>();
            if (ImGui::CollapsingHeader("Lighting", ImGuiTreeNodeFlags_DefaultOpen)) {
                auto& transform = light_entity_.get_component<vulcal::scene::TransformComponent>();
                auto rotation   = glm::degrees(glm::eulerAngles(transform.rotation_));
                if (ImGui::DragFloat3("Rotation (deg)", &rotation.x, 0.5f) && std::isfinite(rotation.x) && std::isfinite(rotation.y) &&
                    std::isfinite(rotation.z)) {
                    transform.rotation_ = glm::normalize(glm::quat(glm::radians(rotation)));
                }
                ImGui::ColorEdit3("Light color", &light.color_.x);
                ImGui::SliderFloat("Intensity", &light.intensity_, 0.0f, 5.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
            }

            if (ImGui::CollapsingHeader("Environment", ImGuiTreeNodeFlags_DefaultOpen)) {
                auto& environment = environment_entity_.get_component<vulcal::scene::EnvironmentComponent>();
                ImGui::ColorEdit3("Ambient", &environment.ambient_color_.x);
                ImGui::ColorEdit3("Background", &environment.clear_color_.x);
            }

            if (ImGui::CollapsingHeader("Shadows", ImGuiTreeNodeFlags_DefaultOpen)) {
                ImGui::Checkbox("Enabled", &light.shadow_enabled_);
                ImGui::BeginDisabled(!light.shadow_enabled_);

                constexpr std::uint32_t sizes[]{ 512, 1024, 2048, 4096 };
                constexpr const char* labels[]{ "512", "1024", "2048", "4096" };
                int selected = 0;
                for (int i = 0; i < 4; ++i) {
                    if (sizes[i] == light.shadow_map_size_) {
                        selected = i;
                    }
                }
                if (ImGui::Combo("Resolution", &selected, labels, 4)) {
                    light.shadow_map_size_ = sizes[selected];
                }

                ImGui::DragFloat("Max distance", &light.shadow_max_distance_, 0.5f, 1.0f, 10000.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
                ImGui::DragFloat("Cascade split", &light.shadow_cascade_lambda_, 0.01f, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                ImGui::DragFloat("Depth bias", &light.shadow_depth_bias_, 0.00001f, 0.0f, 0.05f, "%.5f", ImGuiSliderFlags_AlwaysClamp);
                ImGui::DragFloat("Normal bias (texels)", &light.shadow_normal_bias_, 0.05f, 0.0f, 10.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                ImGui::EndDisabled();
            }
        }
        ImGui::End();
    }

    std::filesystem::path model_path_;
    std::filesystem::path temp_lib_;
    vulcal::asset::AssetManager assets_;
    std::unique_ptr<vulchovy::render::Renderer> renderer_;
    std::unique_ptr<vulcal::asset::GPUResourceRegistry> gpu_resources_;
    std::unique_ptr<vulcal::scene::Scene> scene_;
    vulcal::scene::Entity model_entity_;
    vulcal::scene::Entity camera_entity_;
    vulcal::scene::Entity light_entity_;
    vulcal::scene::Entity environment_entity_;
    std::unique_ptr<vulcal::scene::SceneExtractor> extractor_;
    std::unique_ptr<apps::ImGuiIntegration> imgui_;
    std::string model_name_;
    std::size_t vertex_count_   = 0;
    std::size_t triangle_count_ = 0;
    bool rotate_model_          = true;
    float angle_                = 0.0f;
    float rotate_speed_         = 60.0f;
};

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "Usage: model_viewer <path-to-obj-gltf-glb-or-fbx>\n";
        return 1;
    }

    const std::filesystem::path model_path = argv[1];
    std::error_code error;
    if (!std::filesystem::is_regular_file(model_path, error)) {
        std::cerr << "[model_viewer] Model file not found: " << model_path.string() << '\n';
        return 1;
    }

    engine::ApplicationCreateInfo info;
    info.width  = 1280;
    info.height = 720;
    info.title  = "VulcalEngine - Model Viewer";

    engine::Application app(info);
    try {
        app.push_layer(std::make_unique<ModelViewerLayer>(model_path));
    } catch (const std::exception& exception) {
        std::cerr << "[model_viewer] Failed to load model: " << exception.what() << '\n';
        return 1;
    }
    app.run();
    return 0;
}
