#include "scene/scene_extractor.h"

#include "base/profiler.h"

#include "asset/gpu_resource_registry.h"
#include "base/logger.h"
#include "base/math.h"
#include "scene/components.h"
#include "scene/scene.h"
#include "scene/text_layout.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <unordered_map>

namespace vulcal::scene {
namespace {

struct WorldTransform {
    glm::mat4 matrix_{ 1.0f };
    glm::quat rotation_{ 1.0f, 0.0f, 0.0f, 0.0f };
};

using WorldTransformMap = std::unordered_map<entt::entity, WorldTransform>;

void compute_subtree_transforms(const entt::registry& registry, entt::entity handle, const WorldTransform& parent_world,
                                WorldTransformMap& out) {
    if (!registry.valid(handle)) return;
    const auto* transform = registry.try_get<TransformComponent>(handle);
    const WorldTransform world = transform
        ? WorldTransform{
              .matrix_   = parent_world.matrix_ * transform->matrix(),
              .rotation_ = glm::normalize(parent_world.rotation_ * base::math::safe_normalize(transform->rotation_)),
          }
        : parent_world;
    out.emplace(handle, world);

    if (const auto* hierarchy = registry.try_get<HierarchyComponent>(handle)) {
        for (const auto child: hierarchy->children_) {
            compute_subtree_transforms(registry, child, world, out);
        }
    }
}

WorldTransformMap compute_world_transforms(const Scene& scene) {
    WorldTransformMap out;
    const auto& registry = scene.registry();
    const auto view      = registry.view<const HierarchyComponent>();
    out.reserve(view.size());
    for (const auto entity: view) {
        if (view.get<const HierarchyComponent>(entity).parent_ == entt::null) {
            compute_subtree_transforms(registry, entity, WorldTransform{}, out);
        }
    }
    return out;
}

WorldTransform lookup_world_transform(const WorldTransformMap& world_transforms, entt::entity entity,
                                      const TransformComponent& fallback) {
    if (const auto it = world_transforms.find(entity); it != world_transforms.end()) {
        return it->second;
    }
    return WorldTransform{ .matrix_ = fallback.matrix(), .rotation_ = base::math::safe_normalize(fallback.rotation_) };
}

struct CameraSelection {
    const CameraComponent* camera_ = nullptr;
    glm::mat4 world_transform_{ 1.0f };
};

CameraSelection find_camera(const Scene& scene, const WorldTransformMap& world_transforms,
                            SceneExtractor::CameraPolicy policy) {
    const auto view = scene.registry().view<const TransformComponent, const CameraComponent>();
    CameraSelection result;

    for (const auto entity: view) {
        const auto& camera    = view.get<const CameraComponent>(entity);
        const auto& transform = view.get<const TransformComponent>(entity);
        const auto world      = lookup_world_transform(world_transforms, entity, transform).matrix_;

        if (result.camera_ == nullptr) {
            result.camera_          = &camera;
            result.world_transform_ = world;
        }

        if (policy == SceneExtractor::CameraPolicy::Primary && camera.primary_) {
            return CameraSelection{ &camera, world };
        }
    }

    return result;
}

struct UIRect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
};

UIRect compute_rect_transform(const UIRect& parent, const RectTransformComponent& rt) {
    const float ax0 = parent.x + parent.w * rt.anchor_min_.x;
    const float ax1 = parent.x + parent.w * rt.anchor_max_.x;
    const float ay0 = parent.y + parent.h * rt.anchor_min_.y;
    const float ay1 = parent.y + parent.h * rt.anchor_max_.y;

    const float w = (ax1 - ax0) + rt.size_delta_.x;
    const float h = (ay1 - ay0) + rt.size_delta_.y;
    const float x = ax0 + (ax1 - ax0) * rt.pivot_.x + rt.anchored_position_.x - w * rt.pivot_.x;
    const float y = ay0 + (ay1 - ay0) * rt.pivot_.y + rt.anchored_position_.y - h * rt.pivot_.y;
    return UIRect{ x, y, w, h };
}

void extract_ui_subtree(const entt::registry& registry, entt::entity entity, const UIRect& parent_rect,
                        float scale_factor, std::int32_t canvas_order,
                        asset::GPUResourceRegistry& gpu_resources,
                        std::vector<vulchovy::render::UIQuadItem>& out_quads) {
    if (!registry.valid(entity)) return;

    UIRect current_rect = parent_rect;
    if (const auto* rt = registry.try_get<RectTransformComponent>(entity)) {
        current_rect = compute_rect_transform(parent_rect, *rt);
    }

    const UIRect pixel_rect{
        current_rect.x * scale_factor,
        current_rect.y * scale_factor,
        current_rect.w * scale_factor,
        current_rect.h * scale_factor,
    };

    if (const auto* img = registry.try_get<UIImageComponent>(entity); img && img->visible_) {
        vulchovy::render::TextureHandle tex{};
        bool valid_tex = true;
        if (!img->texture_asset_id_.is_nil()) {
            tex = gpu_resources.resolve(img->texture_asset_id_);
            valid_tex = (tex.value_ != 0);
        }
        if (valid_tex) {
            out_quads.push_back(vulchovy::render::UIQuadItem{
                .texture_       = tex,
                .rect_          = { pixel_rect.x, pixel_rect.y, pixel_rect.w, pixel_rect.h },
                .uv_rect_       = img->uv_rect_,
                .color_         = img->color_,
                .sorting_order_ = canvas_order * 1000 + img->sorting_order_,
                .shader_mode_   = vulchovy::render::UIShaderMode::Image,
            });
        }
    }

    if (const auto* txt = registry.try_get<UITextComponent>(entity);
        txt && txt->visible_ && !txt->font_asset_id_.is_nil() && !txt->text_.empty()) {
        const auto tex = gpu_resources.resolve(txt->font_asset_id_);
        const auto* font = gpu_resources.find_font_data(txt->font_asset_id_);
        if (tex.value_ != 0 && font != nullptr) {
            float origin_x = pixel_rect.x;
            switch (txt->h_align_) {
                case TextHAlign::Left:   origin_x = pixel_rect.x; break;
                case TextHAlign::Center: origin_x = pixel_rect.x + pixel_rect.w * 0.5f; break;
                case TextHAlign::Right:  origin_x = pixel_rect.x + pixel_rect.w; break;
            }
            float origin_y = pixel_rect.y;
            switch (txt->v_align_) {
                case TextVAlign::Top:    origin_y = pixel_rect.y; break;
                case TextVAlign::Middle: origin_y = pixel_rect.y + pixel_rect.h * 0.5f; break;
                case TextVAlign::Bottom: origin_y = pixel_rect.y + pixel_rect.h; break;
            }

            const auto quads = TextLayout::layout(*font, txt->text_, TextLayoutOptions{
                .font_size_ = txt->font_size_ * scale_factor,
                .h_align_   = txt->h_align_,
                .v_align_   = txt->v_align_,
                .y_up_      = false,
            });

            const auto mode = font->mode_ == asset::FontAtlasMode::MSDF
                ? vulchovy::render::UIShaderMode::MSDF
                : vulchovy::render::UIShaderMode::Image;
            const std::int32_t order = canvas_order * 1000 + txt->sorting_order_;

            for (const auto& q : quads) {
                out_quads.push_back(vulchovy::render::UIQuadItem{
                    .texture_       = tex,
                    .rect_          = { origin_x + q.rect_.x, origin_y + q.rect_.y,
                                        q.rect_.z - q.rect_.x, q.rect_.w - q.rect_.y },
                    .uv_rect_       = q.uv_rect_,
                    .color_         = txt->color_,
                    .sorting_order_ = order,
                    .shader_mode_   = mode,
                    .px_range_      = font->px_range_,
                });
            }
        }
    }

    if (const auto* hierarchy = registry.try_get<HierarchyComponent>(entity)) {
        for (const auto child : hierarchy->children_) {
            extract_ui_subtree(registry, child, current_rect, scale_factor, canvas_order, gpu_resources, out_quads);
        }
    }
}

} // namespace

SceneExtractor::SceneExtractor(asset::GPUResourceRegistry& gpu_resources) : gpu_resources_(&gpu_resources) {}

vulchovy::render::Environment SceneExtractor::make_environment(const EnvironmentComponent& environment) const {
    vulchovy::render::TextureHandle skybox{};
    if (!environment.skybox_texture_.is_nil() && gpu_resources_) {
        skybox = gpu_resources_->resolve(environment.skybox_texture_);
    }
    return vulchovy::render::Environment{
        .ambient_color_   = environment.ambient_color_,
        .clear_color_     = environment.clear_color_,
        .skybox_          = skybox,
        .skybox_enabled_  = environment.skybox_enabled_,
        .hdr_enabled_     = environment.hdr_enabled_,
        .bloom_enabled_   = environment.bloom_enabled_,
        .bloom_threshold_ = environment.bloom_threshold_,
        .bloom_intensity_ = environment.bloom_intensity_,
        .exposure_        = environment.exposure_,
        .ibl_intensity_   = environment.ibl_intensity_,
        .anti_aliasing_   = [&] {
            switch (environment.anti_aliasing_) {
                case AntiAliasingMode::None: return vulchovy::render::AntiAliasingMode::None;
                case AntiAliasingMode::FXAA: return vulchovy::render::AntiAliasingMode::FXAA;
                case AntiAliasingMode::TAA:  return vulchovy::render::AntiAliasingMode::TAA;
            }
            return vulchovy::render::AntiAliasingMode::FXAA;
        }(),
        .ao_enabled_      = environment.ao_enabled_,
        .ao_radius_       = environment.ao_radius_,
        .ao_intensity_    = environment.ao_intensity_,
        .cas_enabled_     = environment.cas_enabled_,
        .cas_sharpness_   = environment.cas_sharpness_,
    };
}

vulchovy::render::RenderData SceneExtractor::extract(const Scene& scene, float aspect) const {
    Options options;
    options.aspect_ = aspect;
    return extract(scene, options);
}

vulchovy::render::RenderData SceneExtractor::extract(const Scene& scene, const Options& options) const {
    VULCAL_PROFILE_SCOPE();
    VULCAL_PROFILE_PLOT("Scene/Entities", scene.registry().view<const IDComponent>().size());
    vulchovy::render::RenderData data;
    const auto world_transforms = compute_world_transforms(scene);

    if (options.camera_override_) {
        data.camera_ = *options.camera_override_;
    } else {
        if (!std::isfinite(options.aspect_) || options.aspect_ <= 0.0f) {
            throw std::invalid_argument("SceneExtractor: camera aspect must be positive and finite");
        }
        const auto camera = find_camera(scene, world_transforms, options.camera_policy_);
        if (camera.camera_ == nullptr) {
            base::log::error("[scene] scene has no camera");
            throw std::runtime_error("SceneExtractor: scene has no camera");
        }
        data.camera_ = make_camera_data(*camera.camera_, camera.world_transform_, options.aspect_);
    }

    const auto environment_view = scene.registry().view<const EnvironmentComponent>();
    if (!environment_view.empty()) {
        data.environment_ = make_environment(environment_view.get<const EnvironmentComponent>(environment_view.front()));
    }

    const auto light_view = scene.registry().view<const TransformComponent, const LightComponent>();
    for (const auto entity: light_view) {
        const auto& light     = light_view.get<const LightComponent>(entity);
        const auto& transform = light_view.get<const TransformComponent>(entity);
        const auto world      = lookup_world_transform(world_transforms, entity, transform);
        switch (light.type_) {
            case LightType::Directional:
                if (!data.directional_light_) {
                    data.directional_light_ = make_directional_light(light, world.rotation_);
                }
                break;
            case LightType::Point:
                data.point_lights_.push_back(make_point_light(light, world.matrix_));
                break;
        }
    }

    const auto render_view = scene.registry().view<const TransformComponent, const MeshRendererComponent>();
    for (const auto entity: render_view) {
        const auto& transform = render_view.get<const TransformComponent>(entity);
        const auto& renderer  = render_view.get<const MeshRendererComponent>(entity);
        if (!renderer.visible_ || renderer.mesh_asset_id_.is_nil() || !gpu_resources_) {
            continue;
        }

        const auto mesh = gpu_resources_->resolve(renderer.mesh_asset_id_);
        if (mesh.value_ == 0) continue;

        std::vector<vulchovy::render::MaterialHandle> materials;
        if (!renderer.material_slots_.empty()) {
            materials.reserve(renderer.material_slots_.size());
            bool all_valid = true;
            for (const auto& mat_id: renderer.material_slots_) {
                const auto handle = gpu_resources_->resolve(mat_id);
                if (handle.value_ == 0) {
                    all_valid = false;
                    break;
                }
                materials.push_back(handle);
            }
            if (!all_valid) continue;
        } else {
            const auto material = gpu_resources_->resolve(renderer.material_asset_id_);
            if (material.value_ == 0) continue;
            materials.push_back(material);
        }

        data.meshes_.push_back(vulchovy::render::MeshItem{
            .mesh_            = mesh,
            .materials_       = std::move(materials),
            .world_transform_ = lookup_world_transform(world_transforms, entity, transform).matrix_,
            .entity_id_       = entt::to_integral(entity) + 1u,
        });
    }

    const auto sprite_view = scene.registry().view<const TransformComponent, const SpriteRendererComponent>();
    for (const auto entity: sprite_view) {
        const auto& transform = sprite_view.get<const TransformComponent>(entity);
        const auto& sprite    = sprite_view.get<const SpriteRendererComponent>(entity);
        if (!sprite.visible_ || !gpu_resources_) {
            continue;
        }

        vulchovy::render::TextureHandle texture{};
        if (!sprite.texture_asset_id_.is_nil()) {
            texture = gpu_resources_->resolve(sprite.texture_asset_id_);
            if (texture.value_ == 0) continue;
        }

        data.sprites_.push_back(vulchovy::render::SpriteItem{
            .texture_         = texture,
            .color_           = sprite.color_,
            .uv_rect_         = sprite.uv_rect_,
            .pivot_           = sprite.pivot_,
            .flip_x_          = sprite.flip_x_,
            .flip_y_          = sprite.flip_y_,
            .sorting_order_   = sprite.sorting_order_,
            .world_transform_ = lookup_world_transform(world_transforms, entity, transform).matrix_,
            .entity_id_       = entt::to_integral(entity) + 1u,
        });
    }

    // 3D World Text & Billboards (rendered via SpritePass in world space).
    const auto world_text_view = scene.registry().view<const TransformComponent, const WorldTextComponent>();
    for (const auto entity : world_text_view) {
        const auto& transform = world_text_view.get<const TransformComponent>(entity);
        const auto& wt        = world_text_view.get<const WorldTextComponent>(entity);
        if (!wt.visible_ || wt.font_asset_id_.is_nil() || wt.text_.empty() || !gpu_resources_) {
            continue;
        }

        const auto tex   = gpu_resources_->resolve(wt.font_asset_id_);
        const auto* font = gpu_resources_->find_font_data(wt.font_asset_id_);
        if (tex.value_ == 0 || font == nullptr) continue;

        const auto world     = lookup_world_transform(world_transforms, entity, transform);
        const glm::vec3 pos  = glm::vec3(world.matrix_[3]);
        const float sx       = glm::length(glm::vec3(world.matrix_[0]));
        const float sy       = glm::length(glm::vec3(world.matrix_[1]));
        const float sz       = glm::length(glm::vec3(world.matrix_[2]));

        glm::vec3 right{ 1.0f, 0.0f, 0.0f };
        glm::vec3 up{ 0.0f, 1.0f, 0.0f };
        glm::vec3 forward{ 0.0f, 0.0f, 1.0f };

        if (wt.billboard_ == BillboardMode::None) {
            right   = world.rotation_ * right;
            up      = world.rotation_ * up;
            forward = world.rotation_ * forward;
        } else if (wt.billboard_ == BillboardMode::Spherical) {
            glm::vec3 dir = data.camera_.position_ - pos;
            if (glm::dot(dir, dir) > 1e-6f) {
                forward = glm::normalize(dir);
            }
            const glm::vec3 raw_cam_up{ data.camera_.view_[0][1], data.camera_.view_[1][1], data.camera_.view_[2][1] };
            const glm::vec3 cam_up = glm::length(raw_cam_up) > 1e-6f
                ? glm::normalize(raw_cam_up)
                : glm::vec3(0.0f, 1.0f, 0.0f);
            right = glm::cross(cam_up, forward);
            if (glm::dot(right, right) > 1e-6f) {
                right = glm::normalize(right);
            } else {
                right = glm::vec3(1.0f, 0.0f, 0.0f);
            }
            up = glm::cross(forward, right);
        } else { // Cylindrical (Y-axis locked)
            glm::vec3 dir = data.camera_.position_ - pos;
            dir.y = 0.0f;
            if (glm::dot(dir, dir) > 1e-6f) {
                forward = glm::normalize(dir);
            }
            up    = glm::vec3(0.0f, 1.0f, 0.0f);
            right = glm::normalize(glm::cross(up, forward));
        }

        const auto quads = TextLayout::layout(*font, wt.text_, TextLayoutOptions{
            .font_size_ = wt.font_size_,
            .h_align_   = wt.h_align_,
            .v_align_   = wt.v_align_,
            .y_up_      = true,
        });

        const std::uint32_t eid = entt::to_integral(entity) + 1u;
        for (const auto& q : quads) {
            const float qw = (q.rect_.z - q.rect_.x) * sx;
            const float qh = (q.rect_.w - q.rect_.y) * sy;
            const float cx = (q.rect_.x + q.rect_.z) * 0.5f * sx;
            const float cy = (q.rect_.y + q.rect_.w) * 0.5f * sy;

            glm::mat4 m{ 1.0f };
            m[0] = glm::vec4(right * qw, 0.0f);
            m[1] = glm::vec4(up * qh, 0.0f);
            m[2] = glm::vec4(forward * sz, 0.0f);
            m[3] = glm::vec4(pos + right * cx + up * cy, 1.0f);

            data.sprites_.push_back(vulchovy::render::SpriteItem{
                .texture_         = tex,
                .color_           = wt.color_,
                .uv_rect_         = q.uv_rect_,
                .pivot_           = { 0.5f, 0.5f },
                .sorting_order_   = wt.sorting_order_,
                .world_transform_ = m,
                .entity_id_       = eid,
            });
        }
    }

    // Screen-space 2D UI (drawn by UIPass after post-processing).
    if (gpu_resources_) {
        float vp_w = static_cast<float>(options.viewport_width_);
        float vp_h = static_cast<float>(options.viewport_height_);
        if (vp_w <= 0.0f || vp_h <= 0.0f) {
            const float aspect = (std::isfinite(options.aspect_) && options.aspect_ > 0.0f)
                ? options.aspect_
                : (16.0f / 9.0f);
            vp_h = 720.0f;
            vp_w = vp_h * aspect;
        }

        const auto canvas_view = scene.registry().view<const UICanvasComponent>();
        for (const auto canvas_entity : canvas_view) {
            const auto& canvas = canvas_view.get<const UICanvasComponent>(canvas_entity);
            float scale_factor = 1.0f;
            if (canvas.scale_mode_ == UIScaleMode::ScaleWithScreenSize &&
                canvas.reference_resolution_.x > 0.0f && canvas.reference_resolution_.y > 0.0f) {
                const float log_w = std::log2(vp_w / canvas.reference_resolution_.x);
                const float log_h = std::log2(vp_h / canvas.reference_resolution_.y);
                const float t     = std::clamp(canvas.match_width_or_height_, 0.0f, 1.0f);
                scale_factor      = std::exp2(log_w + (log_h - log_w) * t);
            }
            const UIRect canvas_rect{ 0.0f, 0.0f, vp_w / scale_factor, vp_h / scale_factor };
            extract_ui_subtree(scene.registry(), canvas_entity, canvas_rect, scale_factor,
                               canvas.sorting_order_, *gpu_resources_, data.ui_quads_);
        }
    }

    return data;
}

} // namespace vulcal::scene
