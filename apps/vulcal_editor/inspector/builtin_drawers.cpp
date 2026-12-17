#include "vulcal_editor/inspector/property_editor.h"

#include "asset/builtin_meshes.h"
#include "base/path_utils.h"
#include "base/string_utils.h"
#include "scene/components.h"
#include "vulcal_editor/editor_actions.h"
#include "vulcal_editor/panels/asset_browser_panel.h"

#include <cmath>
#include <filesystem>
#include <glm/gtc/quaternion.hpp>
#include <imgui.h>
#include <initializer_list>
#include <string_view>
#include <unordered_map>

namespace editor {
namespace {
using namespace vulcal::scene;
using vulcal::reflect::Range;

struct CachedEuler {
    glm::quat quat_{ 1.0f, 0.0f, 0.0f, 0.0f };
    glm::vec3 degrees_{ 0.0f };
};

bool rotation(const InspectorField& field) {
    static std::unordered_map<ImGuiID, CachedEuler> cache;
    const auto id = ImGui::GetID(field.label_.c_str());
    const auto q  = glm::normalize(field.value_.get<glm::quat>());

    auto& entry = cache[id];
    if (std::abs(glm::dot(q, entry.quat_)) < 0.99999f) {
        entry.quat_    = q;
        entry.degrees_ = glm::degrees(glm::eulerAngles(q));
    }

    auto degrees = entry.degrees_;
    if (!ImGui::DragFloat3(field.label_.c_str(), &degrees.x, field.step())) return false;
    for (int i = 0; i < 3; ++i) {
        if (!std::isfinite(degrees[i])) return false;
    }

    const auto next_quat = glm::normalize(glm::quat(glm::radians(degrees)));
    entry.quat_          = next_quat;
    entry.degrees_       = degrees;
    field.value_.set(next_quat);
    return true;
}

bool scale(const InspectorField& field) {
    if (!field.draw_default()) return false;
    auto value = field.value_.get<glm::vec3>();
    for (int i = 0; i < 3; ++i) {
        if (std::abs(value[i]) < 0.0001f) value[i] = std::copysign(0.0001f, value[i]);
    }
    field.value_.set(value);
    return true;
}

bool camera(const InspectorGroup& group) {
    const auto& camera = group.object_.get<CameraComponent>();
    bool changed = group.draw("primary");
    changed |= group.draw("projection");
    if (camera.projection_type_ == CameraComponent::ProjectionType::Perspective) {
        changed |= group.draw("perspective_fov_y");
        ImGui::TextDisabled("Aspect: from render target");
        changed |= group.draw("perspective_near", Range{ 0.001, camera.perspective_far_ - 0.01f });
        changed |= group.draw("perspective_far", Range{ camera.perspective_near_ + 0.01f, 100000 });
    } else {
        changed |= group.draw("orthographic_left", Range{ -100000, camera.orthographic_right_ - 0.01f });
        changed |= group.draw("orthographic_right", Range{ camera.orthographic_left_ + 0.01f, 100000 });
        changed |= group.draw("orthographic_bottom", Range{ -100000, camera.orthographic_top_ - 0.01f });
        changed |= group.draw("orthographic_top", Range{ camera.orthographic_bottom_ + 0.01f, 100000 });
        changed |= group.draw("orthographic_near", Range{ 0.001, camera.orthographic_far_ - 0.01f });
        changed |= group.draw("orthographic_far", Range{ camera.orthographic_near_ + 0.01f, 100000 });
    }
    ImGui::TextDisabled("Viewport uses the independent editor camera.");
    return changed;
}

bool light(const InspectorGroup& group) {
    const auto& light = group.object_.get<LightComponent>();
    bool changed = group.draw("type");
    const bool point = light.type_ == LightType::Point;
    ImGui::TextDisabled("%s", point ? "Position follows Transform translation." : "Direction follows Transform rotation (local -Z).");
    changed |= group.draw("color");
    changed |= group.draw("intensity");
    if (point) {
        changed |= group.draw("range");
        return changed;
    }
    changed |= group.draw("shadow_enabled");
    ImGui::BeginDisabled(!light.shadow_enabled_);
    changed |= group.draw("shadow_map_size");
    changed |= group.draw("shadow_max_distance");
    changed |= group.draw("shadow_cascade_lambda");
    changed |= group.draw("shadow_caster_extrusion");
    changed |= group.draw("shadow_depth_bias");
    changed |= group.draw("shadow_normal_bias");
    ImGui::EndDisabled();
    return changed;
}

bool environment(const InspectorGroup& group) {
    const auto& environment = group.object_.get<EnvironmentComponent>();
    bool changed = group.draw("ambient_color");
    changed |= group.draw("clear_color");
    changed |= group.draw("skybox_enabled");
    changed |= group.draw("ibl_intensity");
    changed |= group.draw("skybox_texture");
    changed |= group.draw("hdr_enabled");
    ImGui::BeginDisabled(!environment.hdr_enabled_);
    changed |= group.draw("exposure");
    changed |= group.draw("bloom_enabled");
    ImGui::BeginDisabled(!environment.bloom_enabled_);
    changed |= group.draw("bloom_threshold");
    changed |= group.draw("bloom_intensity");
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    changed |= group.draw("anti_aliasing");
    changed |= group.draw("ao_enabled");
    ImGui::BeginDisabled(!environment.ao_enabled_);
    changed |= group.draw("ao_radius");
    changed |= group.draw("ao_intensity");
    ImGui::EndDisabled();
    changed |= group.draw("cas_enabled");
    ImGui::BeginDisabled(!environment.cas_enabled_);
    changed |= group.draw("cas_sharpness");
    ImGui::EndDisabled();
    return changed;
}

bool collider_3d(const InspectorGroup& group) {
    const auto& collider = group.object_.get<Collider3DComponent>();
    bool changed         = group.draw("shape");
    switch (collider.shape_) {
        case Collider3DShape::Box:
            changed |= group.draw("half_extents");
            break;
        case Collider3DShape::Sphere:
            changed |= group.draw("radius");
            break;
        case Collider3DShape::Capsule:
            changed |= group.draw("radius");
            changed |= group.draw("height");
            break;
    }
    changed |= group.draw("offset");
    changed |= group.draw("density");
    changed |= group.draw("friction");
    changed |= group.draw("restitution");
    changed |= group.draw("is_trigger");
    return changed;
}

bool collider_2d(const InspectorGroup& group) {
    const auto& collider = group.object_.get<Collider2DComponent>();
    bool changed         = group.draw("shape");
    switch (collider.shape_) {
        case Collider2DShape::Box:
            changed |= group.draw("half_extents");
            break;
        case Collider2DShape::Circle:
            changed |= group.draw("radius");
            break;
        case Collider2DShape::Capsule:
            changed |= group.draw("radius");
            changed |= group.draw("height");
            break;
    }
    changed |= group.draw("offset");
    changed |= group.draw("density");
    changed |= group.draw("friction");
    changed |= group.draw("restitution");
    changed |= group.draw("is_trigger");
    return changed;
}

void import_button(const InspectorField& field, void (EditorActions::*action)()) {
    ImGui::SameLine();
    ImGui::BeginDisabled(!field.actions_.can_import_);
    if (ImGui::Button("...##Import")) field.actions_.pending_ = action;
    ImGui::EndDisabled();
}

void accept_asset_drop(const InspectorField& field, std::initializer_list<std::string_view> extensions,
                       void (EditorActions::*action)(const std::filesystem::path&)) {
    if (!field.actions_.can_import_ || !ImGui::BeginDragDropTarget()) return;
    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(AssetBrowserPanel::kAssetDragPayload)) {
        const auto dropped = base::path_from_utf8(std::string_view(static_cast<const char*>(payload->Data)));
        const auto ext     = base::lowercase_extension(dropped);
        for (const auto allowed: extensions) {
            if (ext == allowed) {
                field.actions_.pending_action_ = [dropped, action](EditorActions& act) { (act.*action)(dropped); };
                break;
            }
        }
    }
    ImGui::EndDragDropTarget();
}

} // namespace

void register_builtin_drawers(PropertyEditor& editor) {
    editor.field<TransformComponent>("rotation", rotation);
    editor.field<TransformComponent>("scale", scale);
    editor.component<CameraComponent>(camera);
    editor.field<CameraComponent>("perspective_fov_y", [](const InspectorField& field) {
        auto degrees = glm::degrees(field.value_.get<float>());
        if (!ImGui::SliderFloat(field.label_.c_str(), &degrees, 1.0f, 179.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp) ||
            !std::isfinite(degrees)) return false;
        field.value_.set(glm::radians(degrees));
        return true;
    });
    editor.component<LightComponent>(light);
    editor.field<LightComponent>("shadow_map_size", [](const InspectorField& field) {
        constexpr std::uint32_t sizes[]{ 512, 1024, 2048, 4096 };
        constexpr const char* labels[]{ "512", "1024", "2048", "4096" };
        int index = -1;
        for (int i = 0; i < 4; ++i) {
            if (sizes[i] == field.value_.get<std::uint32_t>()) index = i;
        }
        if (!ImGui::Combo(field.label_.c_str(), &index, labels, 4)) return false;
        field.value_.set(sizes[index]);
        return true;
    });
    editor.component<EnvironmentComponent>(environment);
    editor.component<Collider3DComponent>(collider_3d);
    editor.component<Collider2DComponent>(collider_2d);
    editor.field<EnvironmentComponent>("skybox_texture", [](const InspectorField& field) {
        field.draw_default();
        accept_asset_drop(field, { ".hdr", ".exr", ".png", ".jpg", ".jpeg", ".bmp", ".tga" },
                          &EditorActions::import_skybox_texture_asset);
        import_button(field, &EditorActions::import_skybox_texture_asset);
        if (field.value_.get<vulcal::asset::TextureAssetID>().is_nil()) return false;
        ImGui::SameLine();
        if (!ImGui::Button("Clear##ClearSkyboxTexture")) return false;
        field.value_.set(vulcal::asset::TextureAssetID{});
        return true;
    });
    editor.field<MeshRendererComponent>("mesh_asset_id", [](const InspectorField& field) {
        field.draw_default();
        accept_asset_drop(field, { ".obj" }, &EditorActions::import_mesh_asset);
        import_button(field, &EditorActions::import_mesh_asset);
        const auto mesh_id = field.value_.get<vulcal::asset::MeshAssetID>();
        if (const auto builtin = vulcal::asset::find_builtin_mesh_type(mesh_id)) {
            const auto name = vulcal::asset::builtin_mesh_name(*builtin);
            ImGui::TextDisabled("Built-in: %.*s", static_cast<int>(name.size()), name.data());
        } else if (mesh_id.is_nil()) {
            ImGui::TextDisabled("Assign a mesh asset to render this entity.");
        }
        return false;
    });
    editor.field<MeshRendererComponent>("material_asset_id", [](const InspectorField& field) {
        field.draw_default();
        accept_asset_drop(field, { ".vmat" }, &EditorActions::import_material_asset);
        import_button(field, &EditorActions::import_material_asset);
        return false;
    });
    editor.field<SpriteRendererComponent>("texture_asset_id", [](const InspectorField& field) {
        field.draw_default();
        accept_asset_drop(field, { ".png", ".jpg", ".jpeg", ".bmp", ".tga", ".dds" },
                          &EditorActions::import_texture_asset);
        import_button(field, &EditorActions::import_texture_asset);
        return false;
    });
    editor.field<AudioSourceComponent>("audio_asset_id", [](const InspectorField& field) {
        field.draw_default();
        accept_asset_drop(field, { ".wav", ".mp3", ".ogg", ".flac" }, &EditorActions::import_audio_asset);
        import_button(field, &EditorActions::import_audio_asset);
        if (field.value_.get<vulcal::asset::AudioAssetID>().is_nil()) return false;
        ImGui::SameLine();
        if (ImGui::Button("Preview##PreviewAudio")) field.actions_.pending_ = &EditorActions::preview_audio_asset;
        ImGui::SameLine();
        if (ImGui::Button("Stop##StopAudio")) field.actions_.pending_ = &EditorActions::stop_audio_preview;
        ImGui::SameLine();
        if (!ImGui::Button("Clear##ClearAudio")) return false;
        field.value_.set(vulcal::asset::AudioAssetID{});
        return true;
    });
    editor.field<ScriptComponent>("path", [](const InspectorField& field) {
        const auto& path = field.value_.get<std::string>();
        ImGui::Text("%s: %s", field.label_.c_str(), path.empty() ? "None" : path.c_str());
        accept_asset_drop(field, { ".lua" }, &EditorActions::assign_script);
        import_button(field, &EditorActions::assign_script);
        return false;
    });
}

} // namespace editor
