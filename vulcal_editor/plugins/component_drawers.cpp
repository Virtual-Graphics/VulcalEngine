#include "vulcal_editor/plugins/builtin_plugins.h"

#include "scene/components.h"
#include "vulcal_editor/core/editor_registry.h"
#include "vulcal_editor/ui/ui_layout.h"

#include <cmath>
#include <imgui.h>

namespace editor {
namespace {
using namespace vulcal::scene;
using vulcal::reflect::Range;

bool rotation(const PropertyField& field) {
    auto degrees = glm::degrees(field.value_.get<glm::vec3>());
    if (!ImGui::DragFloat3("##value", &degrees.x, field.step())) return false;
    for (int i = 0; i < 3; ++i) {
        if (!std::isfinite(degrees[i])) return false;
    }
    field.value_.set(glm::radians(degrees));
    return true;
}

bool scale(const PropertyField& field) {
    if (!field.draw_default()) return false;
    auto value = field.value_.get<glm::vec3>();
    for (int i = 0; i < 3; ++i) {
        if (std::abs(value[i]) < 0.0001f) value[i] = std::copysign(0.0001f, value[i]);
    }
    field.value_.set(value);
    return true;
}

void camera(UILayout& ui, vulcal::reflect::ValueRef object) {
    const auto& camera = object.get<CameraComponent>();
    ui.prop(object, "primary");
    ui.prop(object, "projection");
    if (camera.projection_type_ == CameraComponent::ProjectionType::Perspective) {
        ui.prop(object, "perspective_fov_y");
        ui.hint("Aspect: from render target");
        ui.prop(object, "perspective_near", Range{ 0.001, camera.perspective_far_ - 0.01f });
        ui.prop(object, "perspective_far", Range{ camera.perspective_near_ + 0.01f, 100000 });
    } else {
        ui.prop(object, "orthographic_left", Range{ -100000, camera.orthographic_right_ - 0.01f });
        ui.prop(object, "orthographic_right", Range{ camera.orthographic_left_ + 0.01f, 100000 });
        ui.prop(object, "orthographic_bottom", Range{ -100000, camera.orthographic_top_ - 0.01f });
        ui.prop(object, "orthographic_top", Range{ camera.orthographic_bottom_ + 0.01f, 100000 });
        ui.prop(object, "orthographic_near", Range{ 0.001, camera.orthographic_far_ - 0.01f });
        ui.prop(object, "orthographic_far", Range{ camera.orthographic_near_ + 0.01f, 100000 });
    }
    ui.hint("Viewport uses the independent editor camera.");
}

void light(UILayout& ui, vulcal::reflect::ValueRef object) {
    const auto& light = object.get<LightComponent>();
    ui.prop(object, "type");
    const bool point = light.type_ == LightType::Point;
    ui.hint(point ? "Position follows Transform translation." : "Direction follows Transform rotation (local -Z).");
    ui.prop(object, "color");
    ui.prop(object, "intensity");
    if (point) {
        ui.prop(object, "range");
        return;
    }
    ui.separator();
    ui.prop(object, "shadow_enabled");
    ui.enabled(light.shadow_enabled_, [&](UILayout& shadows) {
        shadows.prop(object, "shadow_map_size");
        shadows.prop(object, "shadow_center");
        shadows.prop(object, "shadow_extent");
        shadows.prop(object, "shadow_near", Range{ 0.001, light.shadow_far_ - 0.01f });
        shadows.prop(object, "shadow_far", Range{ light.shadow_near_ + 0.01f, 100000 });
        shadows.prop(object, "shadow_depth_bias");
        shadows.prop(object, "shadow_normal_bias");
    });
}

void environment(UILayout& ui, vulcal::reflect::ValueRef object) {
    const auto& env = object.get<EnvironmentComponent>();
    ui.prop(object, "ambient_color");
    ui.prop(object, "clear_color");
    ui.prop(object, "skybox_enabled");
    ui.prop(object, "ibl_intensity");
    ui.prop(object, "skybox_texture");
    ui.separator();
    ui.prop(object, "hdr_enabled");
    ui.enabled(env.hdr_enabled_, [&](UILayout& hdr) {
        hdr.prop(object, "exposure");
        hdr.prop(object, "bloom_enabled");
        hdr.enabled(env.bloom_enabled_, [&](UILayout& bloom) {
            bloom.prop(object, "bloom_threshold");
            bloom.prop(object, "bloom_intensity");
        });
    });
}

void import_button(const PropertyField& field, std::string_view id) {
    ImGui::SameLine();
    field.ui_.action(id, true);
}

} // namespace

void ComponentDrawers::register_editor(PluginRegistration& registration) {
    registration.property_drawer<TransformComponent>("rotation", rotation);
    registration.property_drawer<TransformComponent>("scale", scale);
    registration.object_drawer<CameraComponent>(camera);
    registration.property_drawer<CameraComponent>("perspective_fov_y", [](const PropertyField& field) {
        auto degrees = glm::degrees(field.value_.get<float>());
        if (!ImGui::SliderFloat("##value", &degrees, 1.0f, 179.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp) ||
            !std::isfinite(degrees)) return false;
        field.value_.set(glm::radians(degrees));
        return true;
    });
    registration.object_drawer<LightComponent>(light);
    registration.property_drawer<LightComponent>("shadow_map_size", [](const PropertyField& field) {
        constexpr std::uint32_t sizes[]{ 512, 1024, 2048, 4096 };
        constexpr const char* labels[]{ "512", "1024", "2048", "4096" };
        int index = -1;
        for (int i = 0; i < 4; ++i) {
            if (sizes[i] == field.value_.get<std::uint32_t>()) index = i;
        }
        if (!ImGui::Combo("##value", &index, labels, 4)) return false;
        field.value_.set(sizes[index]);
        return true;
    });
    registration.object_drawer<EnvironmentComponent>(environment);
    registration.property_drawer<EnvironmentComponent>("skybox_texture", [](const PropertyField& field) {
        field.draw_default();
        import_button(field, "asset.import_skybox");
        if (field.value_.get<vulcal::asset::TextureAssetID>().is_nil()) return false;
        ImGui::SameLine();
        if (!ImGui::Button("Clear##ClearSkyboxTexture")) return false;
        field.value_.set(vulcal::asset::TextureAssetID{});
        return true;
    });
    registration.property_drawer<MeshRendererComponent>("mesh_asset_id", [](const PropertyField& field) {
        field.draw_default();
        import_button(field, "asset.import_mesh");
        if (field.value_.get<vulcal::asset::MeshAssetID>().is_nil()) ImGui::TextDisabled("Assign a mesh asset to render this entity.");
        return false;
    });
    registration.property_drawer<MeshRendererComponent>("material_asset_id", [](const PropertyField& field) {
        field.draw_default();
        import_button(field, "asset.import_material");
        return false;
    });
    registration.property_drawer<SpriteRendererComponent>("texture_asset_id", [](const PropertyField& field) {
        field.draw_default();
        import_button(field, "asset.import_texture");
        return false;
    });
    registration.property_drawer<ScriptComponent>("path", [](const PropertyField& field) {
        const auto& path = field.value_.get<std::string>();
        field.ui_.label(path.empty() ? "None" : path);
        import_button(field, "script.assign");
        return false;
    });
}

} // namespace editor
