#include "vulcal_editor/inspector/property_editor.h"

#include "asset/asset_id.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <glm/glm.hpp>
#include <imgui.h>
#include <limits>
#include <misc/cpp/imgui_stdlib.h>
#include <type_traits>

namespace editor {
namespace {
using namespace vulcal;

std::string title(std::string_view name) {
    std::string result(name);
    bool first = true;
    for (char& c: result) {
        if (c == '_') c = ' ';
        if (first) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        first = c == ' ';
    }
    return result;
}

template<typename T>
bool commit(const InspectorField& field, const T& value) {
    if (field.value_.read_only() || field.value_.get<T>() == value) return false;
    field.value_.set(value);
    return true;
}

template<typename T>
T bound(double value) {
    if (value <= std::numeric_limits<T>::lowest()) return std::numeric_limits<T>::lowest();
    if (value >= std::numeric_limits<T>::max()) return std::numeric_limits<T>::max();
    return static_cast<T>(value);
}

template<typename T>
bool drag(const InspectorField& field, ImGuiDataType type, T* data, int count = 1) {
    const float step = field.step(std::is_integral_v<T> ? 1.0f : 0.01f);
    const char* format = std::is_floating_point_v<T> && step < 0.001f ? "%.5f" : nullptr;
    T min{}, max{};
    if (field.range_) {
        const auto [low, high] = *field.range_;
        if (!std::isfinite(low) || !std::isfinite(high) || low > high) {
            ImGui::TextDisabled("%s: invalid range", field.label_.c_str());
            return false;
        }
        min = bound<T>(low);
        max = bound<T>(high);
    }
    if (!ImGui::DragScalarN(field.label_.c_str(), type, data, count, step, field.range_ ? &min : nullptr,
                            field.range_ ? &max : nullptr, format, ImGuiSliderFlags_AlwaysClamp)) return false;
    for (int i = 0; i < count; ++i) {
        if (!std::isfinite(data[i])) return false;
        if (field.range_) data[i] = std::clamp(data[i], min, max);
    }
    return true;
}

// ImGui casts its void* to its own scalar type (e.g. ImS64 can differ from int64_t).
template<typename T, typename Storage = T>
bool number(const InspectorField& field, ImGuiDataType type) {
    Storage value = field.value_.get<T>();
    return drag(field, type, &value) && commit(field, static_cast<T>(value));
}

template<glm::length_t N>
bool vector(const InspectorField& field) {
    auto value = field.value_.get<glm::vec<N, float>>();
    if (N >= 3 && field.property_.attributes().has<reflect::Color>()) {
        const bool changed = N == 3 ? ImGui::ColorEdit3(field.label_.c_str(), &value.x)
                                    : ImGui::ColorEdit4(field.label_.c_str(), &value.x);
        if (!changed) return false;
        for (int i = 0; i < N; ++i) {
            if (!std::isfinite(value[i])) return false;
        }
    } else if (!drag(field, ImGuiDataType_Float, &value.x, N)) {
        return false;
    }
    return commit(field, value);
}

bool enumeration(const InspectorField& field, const reflect::TypeInfo& info) {
    const auto entries = info.values();
    const auto current = std::ranges::find_if(entries, [&](const auto& entry) { return entry.matches(field.value_); });
    const auto preview = current == entries.end() ? "Unknown" : title(current->name());
    bool changed = false;
    if (ImGui::BeginCombo(field.label_.c_str(), preview.c_str())) {
        for (const auto& entry: entries) {
            const bool selected = entry.matches(field.value_);
            ImGui::PushID(entry.name().data(), entry.name().data() + entry.name().size());
            if (ImGui::Selectable(title(entry.name()).c_str(), selected) && !selected && !field.value_.read_only()) {
                entry.apply(field.value_);
                changed = true;
            }
            if (selected) ImGui::SetItemDefaultFocus();
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    return changed;
}

template<typename T>
bool asset_label(const InspectorField& field) {
    const auto& id = field.value_.get<T>();
    ImGui::Text("%s: %s", field.label_.c_str(), id.is_nil() ? "None" : id.to_string().c_str());
    return false;
}

} // namespace

std::string inspector_label(std::string_view name, const reflect::Attributes& attributes) {
    if (const auto* display = attributes.find<reflect::DisplayName>()) return display->value_;
    return title(name);
}

float InspectorField::step(float fallback) const {
    const auto* step = property_.attributes().find<reflect::Step>();
    if (!step || !(step->value_ > 0 && step->value_ <= std::numeric_limits<float>::max())) return fallback;
    const auto speed = static_cast<float>(step->value_);
    return speed > 0 ? speed : fallback;
}

bool InspectorField::draw_default() const {
    const auto type = value_.type();
    if (type == typeid(bool)) {
        auto value = value_.get<bool>();
        return ImGui::Checkbox(label_.c_str(), &value) && commit(*this, value);
    }
    if (type == typeid(std::string)) {
        auto text = value_.get<std::string>();
        return ImGui::InputText(label_.c_str(), &text) && commit(*this, text);
    }
    if (type == typeid(float)) return number<float>(*this, ImGuiDataType_Float);
    if (type == typeid(double)) return number<double>(*this, ImGuiDataType_Double);
    if (type == typeid(std::int32_t)) return number<std::int32_t, ImS32>(*this, ImGuiDataType_S32);
    if (type == typeid(std::uint32_t)) return number<std::uint32_t, ImU32>(*this, ImGuiDataType_U32);
    if (type == typeid(std::int64_t)) return number<std::int64_t, ImS64>(*this, ImGuiDataType_S64);
    if (type == typeid(std::uint64_t)) return number<std::uint64_t, ImU64>(*this, ImGuiDataType_U64);
    if (type == typeid(glm::vec2)) return vector<2>(*this);
    if (type == typeid(glm::vec3)) return vector<3>(*this);
    if (type == typeid(glm::vec4)) return vector<4>(*this);
    if (type == typeid(asset::TextureAssetID)) return asset_label<asset::TextureAssetID>(*this);
    if (type == typeid(asset::AudioAssetID)) return asset_label<asset::AudioAssetID>(*this);
    if (type == typeid(asset::MeshAssetID)) return asset_label<asset::MeshAssetID>(*this);
    if (type == typeid(asset::MaterialAssetID)) return asset_label<asset::MaterialAssetID>(*this);
    if (const auto* info = types_.find(type); info && info->is_enum()) return enumeration(*this, *info);
    ImGui::TextDisabled("%s: no property editor", label_.c_str());
    return false;
}

bool InspectorGroup::draw_all() const {
    bool changed = false;
    for (const auto& property: type_.properties()) changed |= editor_.draw_field(*this, property, {});
    return changed;
}

bool InspectorGroup::draw(std::string_view name, std::optional<reflect::Range> range) const {
    return editor_.draw_field(*this, type_.get_property(name), range);
}

bool PropertyEditor::draw_field(const InspectorGroup& group, const reflect::PropertyInfo& property,
                                std::optional<reflect::Range> range) const {
    const auto& attributes = property.attributes();
    if (attributes.has<reflect::Hidden>()) return false;
    if (!range) {
        if (const auto* limits = attributes.find<reflect::Range>()) range = *limits;
    }
    const InspectorField field{ group.types_, property, property.bind(group.object_), inspector_label(property.name(), attributes),
                                range, group.actions_ };
    const FieldDrawer* drawer = nullptr;
    if (const auto it = overrides_.find(group.object_.type()); it != overrides_.end()) {
        const auto& fields = it->second.fields_;
        if (const auto found = fields.find(std::string(property.name())); found != fields.end()) drawer = &found->second;
    }
    ImGui::PushID(property.name().data(), property.name().data() + property.name().size());
    ImGui::BeginDisabled(field.value_.read_only());
    const bool changed = drawer ? (*drawer)(field) : field.draw_default();
    ImGui::EndDisabled();
    ImGui::PopID();
    return changed && !field.value_.read_only();
}

bool PropertyEditor::draw(const reflect::Registry& types, reflect::ValueRef object, InspectorActions& actions) const {
    const InspectorGroup group{ *this, types, types.get(object.type()), object, actions };
    const auto it = overrides_.find(object.type());
    if (it != overrides_.end() && it->second.component_) return it->second.component_(group);
    return group.draw_all();
}

} // namespace editor
