#pragma once

#include "asset/asset_id.h"
#include "audio/audio_engine.h"
#include "base/uuid.h"
#include "scene/text_layout.h"

#include <cstdint>
#include <entt/entity/entity.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <string>
#include <vector>

namespace vulcal::scene {

struct IDComponent {
    base::UUID id_ = base::UUID::generate();
};

struct TagComponent {
    std::string name_ = "Entity";
    bool operator==(const TagComponent&) const = default;
};

struct HierarchyComponent {
    entt::entity parent_ = entt::null;
    std::vector<entt::entity> children_;

    bool operator==(const HierarchyComponent&) const = default;
};

struct TransformComponent {
    glm::vec3 translation_{ 0.0f };
    glm::quat rotation_{ 1.0f, 0.0f, 0.0f, 0.0f };
    glm::vec3 scale_{ 1.0f };

    glm::mat4 matrix() const;
    bool operator==(const TransformComponent&) const = default;
};

struct MeshRendererComponent {
    asset::MeshAssetID mesh_asset_id_;
    asset::MaterialAssetID material_asset_id_;
    std::vector<asset::MaterialAssetID> material_slots_;
    bool visible_ = true;
    bool operator==(const MeshRendererComponent&) const = default;
};

struct SpriteRendererComponent {
    asset::TextureAssetID texture_asset_id_;
    glm::vec4 color_{ 1.0f };
    glm::vec4 uv_rect_{ 0.0f, 0.0f, 1.0f, 1.0f };
    glm::vec2 pivot_{ 0.5f, 0.5f };
    bool flip_x_                = false;
    bool flip_y_                = false;
    std::int32_t sorting_order_ = 0;
    bool visible_               = true;
    bool operator==(const SpriteRendererComponent&) const = default;
};

struct CameraComponent {
    enum class ProjectionType { Perspective, Orthographic };

    ProjectionType projection_type_ = ProjectionType::Perspective;
    bool primary_ = true;

    float perspective_fov_y_ = glm::radians(45.0f);
    float perspective_near_ = 0.1f;
    float perspective_far_ = 100.0f;

    float orthographic_left_ = -1.0f;
    float orthographic_right_ = 1.0f;
    float orthographic_bottom_ = -1.0f;
    float orthographic_top_ = 1.0f;
    float orthographic_near_ = 0.1f;
    float orthographic_far_ = 100.0f;
    bool operator==(const CameraComponent&) const = default;
};

enum class LightType { Directional, Point };

struct LightComponent {
    LightType type_ = LightType::Directional;
    glm::vec3 color_{ 1.0f };
    float intensity_ = 1.0f;
    float range_     = 10.0f;

    bool shadow_enabled_ = true;
    std::uint32_t shadow_map_size_ = 2048;
    float shadow_max_distance_ = 60.0f;
    float shadow_cascade_lambda_ = 0.65f;
    float shadow_caster_extrusion_ = 25.0f;
    float shadow_depth_bias_ = 0.001f;
    float shadow_normal_bias_ = 1.5f;
    bool operator==(const LightComponent&) const = default;
};

enum class AntiAliasingMode { None, FXAA, TAA };

struct EnvironmentComponent {
    glm::vec3 ambient_color_{ 0.1f };
    glm::vec4 clear_color_{ 0.1f, 0.1f, 0.1f, 1.0f };
    asset::TextureAssetID skybox_texture_;
    bool skybox_enabled_   = true;
    bool hdr_enabled_      = true;
    bool bloom_enabled_    = true;
    AntiAliasingMode anti_aliasing_ = AntiAliasingMode::FXAA;
    bool ao_enabled_       = true;
    float ao_radius_       = 0.5f;
    float ao_intensity_    = 1.0f;
    bool cas_enabled_      = false;
    float cas_sharpness_   = 0.5f;
    float bloom_threshold_ = 1.0f;
    float bloom_intensity_ = 0.35f;
    float exposure_        = 1.0f;
    float ibl_intensity_   = 1.0f;
    bool operator==(const EnvironmentComponent&) const = default;
};

struct ScriptComponent {
    std::string script_path_;
    bool operator==(const ScriptComponent&) const = default;
};

struct AudioListenerComponent {
    bool active_ = true;
    bool operator==(const AudioListenerComponent&) const = default;
};

struct AudioSourceComponent {
    asset::AudioAssetID audio_asset_id_;
    audio::AudioBus bus_ = audio::AudioBus::SFX;
    float volume_        = 1.0f;
    float pitch_         = 1.0f;
    bool loop_           = false;
    bool play_on_start_  = true;
    bool spatial_        = true;
    float min_distance_  = 1.0f;
    float max_distance_  = 50.0f;
    float rolloff_       = 1.0f;
    bool operator==(const AudioSourceComponent&) const = default;
};

enum class RigidBody3DType { Static, Kinematic, Dynamic };

struct RigidBody3DComponent {
    RigidBody3DType type_  = RigidBody3DType::Dynamic;
    float linear_damping_  = 0.0f;
    float angular_damping_ = 0.05f;
    float gravity_scale_   = 1.0f;
    bool fixed_rotation_   = false;
    bool is_bullet_        = false;
    bool operator==(const RigidBody3DComponent&) const = default;
};

enum class Collider3DShape { Box, Sphere, Capsule };

struct Collider3DComponent {
    Collider3DShape shape_ = Collider3DShape::Box;
    glm::vec3 half_extents_{ 0.5f, 0.5f, 0.5f };
    float radius_          = 0.5f;
    float height_          = 2.0f;
    glm::vec3 offset_{ 0.0f };
    float density_         = 1.0f;
    float friction_        = 0.6f;
    float restitution_     = 0.0f;
    bool is_trigger_       = false;
    bool operator==(const Collider3DComponent&) const = default;
};

enum class RigidBody2DType { Static, Kinematic, Dynamic };

struct RigidBody2DComponent {
    RigidBody2DType type_  = RigidBody2DType::Dynamic;
    float linear_damping_  = 0.0f;
    float angular_damping_ = 0.05f;
    float gravity_scale_   = 1.0f;
    bool fixed_rotation_   = false;
    bool is_bullet_        = false;
    bool operator==(const RigidBody2DComponent&) const = default;
};

enum class Collider2DShape { Box, Circle, Capsule };

struct Collider2DComponent {
    Collider2DShape shape_ = Collider2DShape::Box;
    glm::vec2 half_extents_{ 0.5f, 0.5f };
    float radius_          = 0.5f;
    float height_          = 2.0f;
    glm::vec2 offset_{ 0.0f };
    float density_         = 1.0f;
    float friction_        = 0.6f;
    float restitution_     = 0.0f;
    bool is_trigger_       = false;
    bool operator==(const Collider2DComponent&) const = default;
};

enum class UIScaleMode : std::uint8_t { ConstantPixelSize = 0, ScaleWithScreenSize = 1 };

struct UICanvasComponent {
    UIScaleMode  scale_mode_ = UIScaleMode::ScaleWithScreenSize;
    glm::vec2    reference_resolution_{ 1280.0f, 720.0f };
    float        match_width_or_height_ = 0.5f;
    std::int32_t sorting_order_         = 0;
    bool         operator==(const UICanvasComponent&) const = default;
};

struct RectTransformComponent {
    glm::vec2 anchor_min_{ 0.5f, 0.5f };
    glm::vec2 anchor_max_{ 0.5f, 0.5f };
    glm::vec2 anchored_position_{ 0.0f, 0.0f };
    glm::vec2 size_delta_{ 100.0f, 100.0f };
    glm::vec2 pivot_{ 0.5f, 0.5f };
    bool      operator==(const RectTransformComponent&) const = default;
};

struct UIImageComponent {
    asset::TextureAssetID texture_asset_id_;
    glm::vec4             color_{ 1.0f };
    glm::vec4             uv_rect_{ 0.0f, 0.0f, 1.0f, 1.0f };
    std::int32_t          sorting_order_ = 0;
    bool                  visible_       = true;
    bool                  operator==(const UIImageComponent&) const = default;
};

struct UITextComponent {
    asset::FontAssetID font_asset_id_;
    std::string        text_{ "Text" };
    float              font_size_     = 24.0f;
    glm::vec4          color_{ 1.0f };
    TextHAlign         h_align_       = TextHAlign::Left;
    TextVAlign         v_align_       = TextVAlign::Top;
    std::int32_t       sorting_order_ = 0;
    bool               visible_       = true;
    bool               operator==(const UITextComponent&) const = default;
};

enum class BillboardMode : std::uint8_t { None = 0, Spherical = 1, Cylindrical = 2 };

struct WorldTextComponent {
    asset::FontAssetID font_asset_id_;
    std::string        text_{ "Text" };
    float              font_size_     = 1.0f;
    glm::vec4          color_{ 1.0f };
    TextHAlign         h_align_       = TextHAlign::Center;
    TextVAlign         v_align_       = TextVAlign::Middle;
    BillboardMode      billboard_     = BillboardMode::Spherical;
    std::int32_t       sorting_order_ = 0;
    bool               visible_       = true;
    bool               operator==(const WorldTextComponent&) const = default;
};

} // namespace vulcal::scene
