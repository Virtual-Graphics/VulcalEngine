#include "scene/scene_schema.h"

#include "serialization/attributes.h"

#include <algorithm>
#include <stdexcept>

namespace vulcal::scene {

const ComponentBinding& SceneSchema::binding(std::type_index type) const {
    const auto it = std::ranges::find(components_, type, &ComponentBinding::type_);
    if (it == components_.end()) throw std::out_of_range("Unregistered scene component");
    return *it;
}

const ComponentBinding* SceneSchema::find_binding(std::string_view key) const {
    const auto it = std::ranges::find(components_, key, &ComponentBinding::key_);
    return it == components_.end() ? nullptr : &*it;
}

void SceneSchema::check_key(const std::string& key) const {
    if (key.empty() || key == "id" || key == "name" || key == "parent" || find_binding(key)) {
        throw std::invalid_argument("Invalid or duplicate scene component key '" + key + "'");
    }
}

SceneSchema::SceneSchema() {
    using reflect::Color;
    using reflect::DisplayName;
    using reflect::Range;
    using reflect::Script;
    using reflect::ScriptAttachable;
    using reflect::Step;
    using serialization::EnumFallback;
    using serialization::OptionalField;
    using Projection = CameraComponent::ProjectionType;

    registry_.type<Projection>("vulcal.camera_projection")
            .value("perspective", Projection::Perspective)
            .value("orthographic", Projection::Orthographic);

    registry_.type<LightType>("vulcal.light_type")
            .value("directional", LightType::Directional)
            .value("point", LightType::Point);

    registry_.type<AntiAliasingMode>("vulcal.anti_aliasing_mode")
            .value("none", AntiAliasingMode::None)
            .value("fxaa", AntiAliasingMode::FXAA)
            .value("taa", AntiAliasingMode::TAA);

    registry_.type<audio::AudioBus>("vulcal.audio_bus")
            .value("master", audio::AudioBus::Master)
            .value("music", audio::AudioBus::Music)
            .value("sfx", audio::AudioBus::SFX);

    registry_.type<RigidBody3DType>("vulcal.rigidbody3d_type")
            .value("static", RigidBody3DType::Static)
            .value("kinematic", RigidBody3DType::Kinematic)
            .value("dynamic", RigidBody3DType::Dynamic);

    registry_.type<Collider3DShape>("vulcal.collider3d_shape")
            .value("box", Collider3DShape::Box)
            .value("sphere", Collider3DShape::Sphere)
            .value("capsule", Collider3DShape::Capsule);

    registry_.type<RigidBody2DType>("vulcal.rigidbody2d_type")
            .value("static", RigidBody2DType::Static)
            .value("kinematic", RigidBody2DType::Kinematic)
            .value("dynamic", RigidBody2DType::Dynamic);

    registry_.type<Collider2DShape>("vulcal.collider2d_shape")
            .value("box", Collider2DShape::Box)
            .value("circle", Collider2DShape::Circle)
            .value("capsule", Collider2DShape::Capsule);

    registry_.type<UIScaleMode>("vulcal.ui_scale_mode")
            .value("constant_pixel_size", UIScaleMode::ConstantPixelSize)
            .value("scale_with_screen_size", UIScaleMode::ScaleWithScreenSize);

    registry_.type<TextHAlign>("vulcal.text_h_align")
            .value("left", TextHAlign::Left)
            .value("center", TextHAlign::Center)
            .value("right", TextHAlign::Right);

    registry_.type<TextVAlign>("vulcal.text_v_align")
            .value("top", TextVAlign::Top)
            .value("middle", TextVAlign::Middle)
            .value("bottom", TextVAlign::Bottom);

    registry_.type<BillboardMode>("vulcal.billboard_mode")
            .value("none", BillboardMode::None)
            .value("spherical", BillboardMode::Spherical)
            .value("cylindrical", BillboardMode::Cylindrical);

    component<TransformComponent>("vulcal.transform", "transform")
            .display_name("Transform")
            .property("translation", &TransformComponent::translation_, Script{}, DisplayName{ "Position" }, Step{ 0.05 })
            .property("rotation", &TransformComponent::rotation_, Script{}, DisplayName{ "Rotation (deg)" }, Step{ 0.5 })
            .property("scale", &TransformComponent::scale_, Script{});

    component<MeshRendererComponent>("vulcal.mesh_renderer", "mesh_renderer")
            .display_name("Mesh Renderer")
            .attribute(ScriptAttachable{})
            .property("mesh_asset_id", &MeshRendererComponent::mesh_asset_id_,
                      Script{ .read_only_ = true }, DisplayName{ "Mesh Asset" })
            .property("material_asset_id", &MeshRendererComponent::material_asset_id_,
                      Script{ .read_only_ = true }, DisplayName{ "Material Asset" })
            .property("material_slots", &MeshRendererComponent::material_slots_,
                      OptionalField{}, reflect::Hidden{})
            .property("visible", &MeshRendererComponent::visible_, Script{});

    component<CameraComponent>("vulcal.camera", "camera")
            .display_name("Camera")
            .attribute(ScriptAttachable{})
            .property("projection", &CameraComponent::projection_type_, Script{}, EnumFallback{ "orthographic" })
            .property("primary", &CameraComponent::primary_, Script{})
            .property("perspective_fov_y", &CameraComponent::perspective_fov_y_, Script{}, DisplayName{ "FOV (deg)" })
            .property("perspective_near", &CameraComponent::perspective_near_, Script{}, DisplayName{ "Near" })
            .property("perspective_far", &CameraComponent::perspective_far_, Script{}, DisplayName{ "Far" })
            .property("orthographic_left", &CameraComponent::orthographic_left_, Script{}, DisplayName{ "Left" })
            .property("orthographic_right", &CameraComponent::orthographic_right_, Script{}, DisplayName{ "Right" })
            .property("orthographic_bottom", &CameraComponent::orthographic_bottom_, Script{}, DisplayName{ "Bottom" })
            .property("orthographic_top", &CameraComponent::orthographic_top_, Script{}, DisplayName{ "Top" })
            .property("orthographic_near", &CameraComponent::orthographic_near_, Script{}, DisplayName{ "Near" })
            .property("orthographic_far", &CameraComponent::orthographic_far_, Script{}, DisplayName{ "Far" });

    component<LightComponent>("vulcal.light", "light")
            .display_name("Light")
            .attribute(ScriptAttachable{})
            .property("type", &LightComponent::type_, Script{}, EnumFallback{ "directional" })
            .property("color", &LightComponent::color_, Script{}, Color{})
            .property("intensity", &LightComponent::intensity_, Script{}, Range{ 0, 100 })
            .property("range", &LightComponent::range_, Script{}, OptionalField{}, Range{ 0.05, 1000 }, Step{ 0.1 })
            .property("shadow_enabled", &LightComponent::shadow_enabled_, Script{}, DisplayName{ "Shadows" })
            .property("shadow_map_size", &LightComponent::shadow_map_size_, DisplayName{ "Shadow resolution" })
            .property("shadow_max_distance", &LightComponent::shadow_max_distance_, Script{}, OptionalField{},
                      DisplayName{ "Max distance" }, Range{ 1, 10000 }, Step{ 0.5 })
            .property("shadow_cascade_lambda", &LightComponent::shadow_cascade_lambda_, Script{}, OptionalField{},
                      DisplayName{ "Cascade split" }, Range{ 0, 1 }, Step{ 0.01 })
            .property("shadow_caster_extrusion", &LightComponent::shadow_caster_extrusion_, Script{}, OptionalField{},
                      DisplayName{ "Caster extrusion" }, Range{ 0, 1000 }, Step{ 0.5 })
            .property("shadow_depth_bias", &LightComponent::shadow_depth_bias_, DisplayName{ "Depth bias" },
                      Range{ 0, 0.05 }, Step{ 0.00001 })
            .property("shadow_normal_bias", &LightComponent::shadow_normal_bias_, DisplayName{ "Normal bias (texels)" },
                      Range{ 0, 10 }, Step{ 0.05 });

    component<EnvironmentComponent>("vulcal.environment", "environment")
            .display_name("Environment")
            .property("ambient_color", &EnvironmentComponent::ambient_color_, Script{}, Color{}, DisplayName{ "Ambient" })
            .property("clear_color", &EnvironmentComponent::clear_color_, Script{}, Color{}, DisplayName{ "Background" })
            .property("skybox_texture", &EnvironmentComponent::skybox_texture_,
                      Script{ .read_only_ = true }, OptionalField{}, DisplayName{ "Texture Asset" })
            .property("skybox_enabled", &EnvironmentComponent::skybox_enabled_, Script{}, OptionalField{}, DisplayName{ "Skybox" })
            .property("hdr_enabled", &EnvironmentComponent::hdr_enabled_,
                      Script{}, OptionalField{}, DisplayName{ "HDR / Tone Mapping" })
            .property("bloom_enabled", &EnvironmentComponent::bloom_enabled_, Script{}, OptionalField{}, DisplayName{ "Bloom" })
            .property("bloom_threshold", &EnvironmentComponent::bloom_threshold_,
                      Script{}, OptionalField{}, Range{ 0, 10 }, Step{ 0.05 })
            .property("bloom_intensity", &EnvironmentComponent::bloom_intensity_, Script{}, OptionalField{}, Range{ 0, 2 })
            .property("exposure", &EnvironmentComponent::exposure_, Script{}, OptionalField{}, Range{ 0.05, 10 }, Step{ 0.02 })
            .property("ibl_intensity", &EnvironmentComponent::ibl_intensity_,
                      Script{}, OptionalField{}, DisplayName{ "IBL Intensity" },
                      Range{ 0, 10 }, Step{ 0.02 })
            .property("anti_aliasing", &EnvironmentComponent::anti_aliasing_,
                      Script{}, OptionalField{}, EnumFallback{ "fxaa" }, DisplayName{ "Anti-Aliasing" })
            .property("ao_enabled", &EnvironmentComponent::ao_enabled_,
                      Script{}, OptionalField{}, DisplayName{ "Ambient Occlusion (GTAO)" })
            .property("ao_radius", &EnvironmentComponent::ao_radius_,
                      Script{}, OptionalField{}, DisplayName{ "AO Radius" },
                      Range{ 0.05, 5.0 }, Step{ 0.05 })
            .property("ao_intensity", &EnvironmentComponent::ao_intensity_,
                      Script{}, OptionalField{}, DisplayName{ "AO Intensity" },
                      Range{ 0.0, 3.0 }, Step{ 0.05 })
            .property("cas_enabled", &EnvironmentComponent::cas_enabled_,
                      Script{}, OptionalField{}, DisplayName{ "Sharpening (CAS)" })
            .property("cas_sharpness", &EnvironmentComponent::cas_sharpness_,
                      Script{}, OptionalField{}, DisplayName{ "Sharpness" },
                      Range{ 0.0, 1.0 }, Step{ 0.02 });

    component<ScriptComponent>("vulcal.script", "script")
            .display_name("Script")
            .property("path", &ScriptComponent::script_path_, DisplayName{ "Script" });

    component<SpriteRendererComponent>("vulcal.sprite_renderer", "sprite_renderer")
            .display_name("Sprite Renderer")
            .attribute(ScriptAttachable{})
            .property("texture_asset_id", &SpriteRendererComponent::texture_asset_id_,
                      Script{ .read_only_ = true }, DisplayName{ "Texture Asset" })
            .property("color", &SpriteRendererComponent::color_, Script{}, Color{})
            .property("uv_rect", &SpriteRendererComponent::uv_rect_, Script{}, DisplayName{ "UV Rect" })
            .property("pivot", &SpriteRendererComponent::pivot_, Script{})
            .property("flip_x", &SpriteRendererComponent::flip_x_, Script{})
            .property("flip_y", &SpriteRendererComponent::flip_y_, Script{})
            .property("sorting_order", &SpriteRendererComponent::sorting_order_, Script{})
            .property("visible", &SpriteRendererComponent::visible_, Script{});

    component<AudioListenerComponent>("vulcal.audio_listener", "audio_listener")
            .display_name("Audio Listener")
            .attribute(ScriptAttachable{})
            .property("active", &AudioListenerComponent::active_, Script{}, DisplayName{ "Active" });

    component<AudioSourceComponent>("vulcal.audio_source", "audio_source")
            .display_name("Audio Source")
            .attribute(ScriptAttachable{})
            .property("audio_asset_id", &AudioSourceComponent::audio_asset_id_,
                      Script{ .read_only_ = true }, DisplayName{ "Audio Asset" })
            .property("bus", &AudioSourceComponent::bus_, Script{}, EnumFallback{ "sfx" }, DisplayName{ "Bus" })
            .property("volume", &AudioSourceComponent::volume_, Script{}, Range{ 0, 4 }, Step{ 0.02 }, DisplayName{ "Volume" })
            .property("pitch", &AudioSourceComponent::pitch_, Script{}, Range{ 0.1, 4 }, Step{ 0.02 }, DisplayName{ "Pitch" })
            .property("loop", &AudioSourceComponent::loop_, Script{}, DisplayName{ "Loop" })
            .property("play_on_start", &AudioSourceComponent::play_on_start_, Script{}, DisplayName{ "Play On Start" })
            .property("spatial", &AudioSourceComponent::spatial_, Script{}, DisplayName{ "3D Spatial" })
            .property("min_distance", &AudioSourceComponent::min_distance_, Script{}, Range{ 0.01, 1000 }, Step{ 0.1 }, DisplayName{ "Min Distance" })
            .property("max_distance", &AudioSourceComponent::max_distance_, Script{}, Range{ 0.1, 10000 }, Step{ 0.5 }, DisplayName{ "Max Distance" })
            .property("rolloff", &AudioSourceComponent::rolloff_, Script{}, Range{ 0, 10 }, Step{ 0.05 }, DisplayName{ "Rolloff" });

    component<RigidBody3DComponent>("vulcal.rigidbody3d", "rigidbody3d")
            .display_name("RigidBody 3D")
            .attribute(ScriptAttachable{})
            .property("type", &RigidBody3DComponent::type_, Script{}, EnumFallback{ "dynamic" }, DisplayName{ "Body Type" })
            .property("linear_damping", &RigidBody3DComponent::linear_damping_, Script{}, Range{ 0, 100 }, Step{ 0.02 }, DisplayName{ "Linear Damping" })
            .property("angular_damping", &RigidBody3DComponent::angular_damping_, Script{}, Range{ 0, 100 }, Step{ 0.02 }, DisplayName{ "Angular Damping" })
            .property("gravity_scale", &RigidBody3DComponent::gravity_scale_, Script{}, Range{ -10, 10 }, Step{ 0.05 }, DisplayName{ "Gravity Scale" })
            .property("fixed_rotation", &RigidBody3DComponent::fixed_rotation_, Script{}, DisplayName{ "Fixed Rotation" })
            .property("is_bullet", &RigidBody3DComponent::is_bullet_, Script{}, DisplayName{ "Continuous (Bullet)" });

    component<Collider3DComponent>("vulcal.collider3d", "collider3d")
            .display_name("Collider 3D")
            .attribute(ScriptAttachable{})
            .property("shape", &Collider3DComponent::shape_, Script{}, EnumFallback{ "box" }, DisplayName{ "Shape" })
            .property("half_extents", &Collider3DComponent::half_extents_, Script{}, OptionalField{}, Step{ 0.05 }, DisplayName{ "Half Extents" })
            .property("radius", &Collider3DComponent::radius_, Script{}, OptionalField{}, Range{ 0.01, 1000 }, Step{ 0.02 }, DisplayName{ "Radius" })
            .property("height", &Collider3DComponent::height_, Script{}, OptionalField{}, Range{ 0.02, 1000 }, Step{ 0.05 }, DisplayName{ "Height" })
            .property("offset", &Collider3DComponent::offset_, Script{}, OptionalField{}, Step{ 0.05 }, DisplayName{ "Center Offset" })
            .property("density", &Collider3DComponent::density_, Script{}, Range{ 0, 10000 }, Step{ 0.1 }, DisplayName{ "Density" })
            .property("friction", &Collider3DComponent::friction_, Script{}, Range{ 0, 1 }, Step{ 0.02 }, DisplayName{ "Friction" })
            .property("restitution", &Collider3DComponent::restitution_, Script{}, Range{ 0, 1 }, Step{ 0.02 }, DisplayName{ "Restitution" })
            .property("is_trigger", &Collider3DComponent::is_trigger_, Script{}, DisplayName{ "Is Trigger" });

    component<RigidBody2DComponent>("vulcal.rigidbody2d", "rigidbody2d")
            .display_name("RigidBody 2D")
            .attribute(ScriptAttachable{})
            .property("type", &RigidBody2DComponent::type_, Script{}, EnumFallback{ "dynamic" }, DisplayName{ "Body Type" })
            .property("linear_damping", &RigidBody2DComponent::linear_damping_, Script{}, Range{ 0, 100 }, Step{ 0.02 }, DisplayName{ "Linear Damping" })
            .property("angular_damping", &RigidBody2DComponent::angular_damping_, Script{}, Range{ 0, 100 }, Step{ 0.02 }, DisplayName{ "Angular Damping" })
            .property("gravity_scale", &RigidBody2DComponent::gravity_scale_, Script{}, Range{ -10, 10 }, Step{ 0.05 }, DisplayName{ "Gravity Scale" })
            .property("fixed_rotation", &RigidBody2DComponent::fixed_rotation_, Script{}, DisplayName{ "Fixed Rotation" })
            .property("is_bullet", &RigidBody2DComponent::is_bullet_, Script{}, DisplayName{ "Continuous (Bullet)" });

    component<Collider2DComponent>("vulcal.collider2d", "collider2d")
            .display_name("Collider 2D")
            .attribute(ScriptAttachable{})
            .property("shape", &Collider2DComponent::shape_, Script{}, EnumFallback{ "box" }, DisplayName{ "Shape" })
            .property("half_extents", &Collider2DComponent::half_extents_, Script{}, OptionalField{}, Step{ 0.05 }, DisplayName{ "Half Extents" })
            .property("radius", &Collider2DComponent::radius_, Script{}, OptionalField{}, Range{ 0.01, 1000 }, Step{ 0.02 }, DisplayName{ "Radius" })
            .property("height", &Collider2DComponent::height_, Script{}, OptionalField{}, Range{ 0.02, 1000 }, Step{ 0.05 }, DisplayName{ "Height" })
            .property("offset", &Collider2DComponent::offset_, Script{}, OptionalField{}, Step{ 0.05 }, DisplayName{ "Center Offset" })
            .property("density", &Collider2DComponent::density_, Script{}, Range{ 0, 10000 }, Step{ 0.1 }, DisplayName{ "Density" })
            .property("friction", &Collider2DComponent::friction_, Script{}, Range{ 0, 1 }, Step{ 0.02 }, DisplayName{ "Friction" })
            .property("restitution", &Collider2DComponent::restitution_, Script{}, Range{ 0, 1 }, Step{ 0.02 }, DisplayName{ "Restitution" })
            .property("is_trigger", &Collider2DComponent::is_trigger_, Script{}, DisplayName{ "Is Trigger" });

    component<UICanvasComponent>("vulcal.ui_canvas", "ui_canvas")
            .display_name("UI Canvas")
            .attribute(ScriptAttachable{})
            .property("scale_mode", &UICanvasComponent::scale_mode_, Script{}, EnumFallback{ "scale_with_screen_size" }, DisplayName{ "Scale Mode" })
            .property("reference_resolution", &UICanvasComponent::reference_resolution_, Script{}, DisplayName{ "Reference Resolution" })
            .property("match_width_or_height", &UICanvasComponent::match_width_or_height_, Script{}, Range{ 0, 1 }, Step{ 0.05 }, DisplayName{ "Match Width/Height" })
            .property("sorting_order", &UICanvasComponent::sorting_order_, Script{}, DisplayName{ "Sorting Order" });

    component<RectTransformComponent>("vulcal.rect_transform", "rect_transform")
            .display_name("Rect Transform")
            .attribute(ScriptAttachable{})
            .property("anchor_min", &RectTransformComponent::anchor_min_, Script{}, Step{ 0.05 }, DisplayName{ "Anchor Min" })
            .property("anchor_max", &RectTransformComponent::anchor_max_, Script{}, Step{ 0.05 }, DisplayName{ "Anchor Max" })
            .property("anchored_position", &RectTransformComponent::anchored_position_, Script{}, Step{ 1.0 }, DisplayName{ "Anchored Position" })
            .property("size_delta", &RectTransformComponent::size_delta_, Script{}, Step{ 1.0 }, DisplayName{ "Size Delta" })
            .property("pivot", &RectTransformComponent::pivot_, Script{}, Step{ 0.05 }, DisplayName{ "Pivot" });

    component<UIImageComponent>("vulcal.ui_image", "ui_image")
            .display_name("UI Image")
            .attribute(ScriptAttachable{})
            .property("texture_asset_id", &UIImageComponent::texture_asset_id_, Script{ .read_only_ = true }, DisplayName{ "Texture Asset" })
            .property("color", &UIImageComponent::color_, Script{}, Color{})
            .property("uv_rect", &UIImageComponent::uv_rect_, Script{}, DisplayName{ "UV Rect" })
            .property("sorting_order", &UIImageComponent::sorting_order_, Script{}, DisplayName{ "Sorting Order" })
            .property("visible", &UIImageComponent::visible_, Script{});

    component<UITextComponent>("vulcal.ui_text", "ui_text")
            .display_name("UI Text")
            .attribute(ScriptAttachable{})
            .property("font_asset_id", &UITextComponent::font_asset_id_, Script{ .read_only_ = true }, DisplayName{ "Font Asset" })
            .property("text", &UITextComponent::text_, Script{})
            .property("font_size", &UITextComponent::font_size_, Script{}, Range{ 1, 512 }, Step{ 1.0 }, DisplayName{ "Font Size" })
            .property("color", &UITextComponent::color_, Script{}, Color{})
            .property("h_align", &UITextComponent::h_align_, Script{}, EnumFallback{ "left" }, DisplayName{ "Horizontal Align" })
            .property("v_align", &UITextComponent::v_align_, Script{}, EnumFallback{ "top" }, DisplayName{ "Vertical Align" })
            .property("sorting_order", &UITextComponent::sorting_order_, Script{}, DisplayName{ "Sorting Order" })
            .property("visible", &UITextComponent::visible_, Script{});

    component<WorldTextComponent>("vulcal.world_text", "world_text")
            .display_name("World Text")
            .attribute(ScriptAttachable{})
            .property("font_asset_id", &WorldTextComponent::font_asset_id_, Script{ .read_only_ = true }, DisplayName{ "Font Asset" })
            .property("text", &WorldTextComponent::text_, Script{})
            .property("font_size", &WorldTextComponent::font_size_, Script{}, Range{ 0.01, 100 }, Step{ 0.05 }, DisplayName{ "Font Size" })
            .property("color", &WorldTextComponent::color_, Script{}, Color{})
            .property("h_align", &WorldTextComponent::h_align_, Script{}, EnumFallback{ "center" }, DisplayName{ "Horizontal Align" })
            .property("v_align", &WorldTextComponent::v_align_, Script{}, EnumFallback{ "middle" }, DisplayName{ "Vertical Align" })
            .property("billboard", &WorldTextComponent::billboard_, Script{}, EnumFallback{ "spherical" }, DisplayName{ "Billboard" })
            .property("sorting_order", &WorldTextComponent::sorting_order_, Script{}, DisplayName{ "Sorting Order" })
            .property("visible", &WorldTextComponent::visible_, Script{});
}

const SceneSchema& scene_schema() {
    static const SceneSchema schema;
    return schema;
}

} // namespace vulcal::scene
