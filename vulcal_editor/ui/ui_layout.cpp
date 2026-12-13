#include "vulcal_editor/ui/ui_layout.h"

#include "vulcal_editor/core/editor_registry.h"
#include "vulcal_editor/ui/editor_style.h"
#include "vulcal_editor/ui/operator_ui.h"
#include "vulcal_editor/ui/ui_scope.h"

#include <algorithm>
#include <imgui.h>
#include <imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>
#include <utility>

namespace editor {
using namespace vulcal;

UILayout::UILayout(UIActions& actions) : actions_(&actions) {}

UILayout::UILayout(const reflect::Registry& types, UIActions& actions)
    : types_(&types), registry_(&actions.registry()), actions_(&actions) {}

void UILayout::next() {
    if (in_tools_) ImGui::SameLine(0, ImGui::GetStyle().ItemInnerSpacing.x);
    else if (in_row_) ImGui::TableNextColumn();
}

void UILayout::label(std::string_view text) {
    next();
    if (text.empty()) ImGui::NewLine();
    else ImGui::TextUnformatted(text.data(), text.data() + text.size());
}

void UILayout::clipped_text(std::string_view text, float width, bool framed) {
    ImGui::Dummy({ std::max(1.0f, width), ImGui::GetFrameHeight() });
    if (!ImGui::IsItemVisible()) return;
    auto start = ImGui::GetItemRectMin();
    auto end = ImGui::GetItemRectMax();
    if (framed) {
        const auto& style = ImGui::GetStyle();
        ImGui::GetWindowDrawList()->AddRectFilled(start, end, ImGui::GetColorU32(ImGuiCol_FrameBg), style.FrameRounding);
        start.x += style.FramePadding.x;
        end.x -= style.FramePadding.x;
    }
    if (text.empty() || end.x <= start.x) return;
    start.y += ImGui::GetStyle().FramePadding.y;
    const auto size = ImGui::CalcTextSize(text.data(), text.data() + text.size());
    ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), start, end, end.x, text.data(), text.data() + text.size(), &size);
    if (size.x > end.x - start.x && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%.*s", static_cast<int>(text.size()), text.data());
}

void UILayout::value_with_tools(std::string_view text, int buttons, const Draw& tools, float width) {
    next();
    if (width <= 0) width = ImGui::GetContentRegionAvail().x;
    const auto stride = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x;
    clipped_text(text, width - buttons * stride, true);
    const auto previous = std::exchange(in_tools_, true);
    ui::ScopeExit end{ [&] { in_tools_ = previous; } };
    tools(*this);
}

void UILayout::same_line() { ImGui::SameLine(); }

void UILayout::hint(std::string_view text) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::PushTextWrapPos(0);
    label(text);
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
}

void UILayout::separator() {
    next();
    ImGui::Separator();
}

void UILayout::row(const Draw& draw, int columns) {
    if (columns <= 0 || columns > 64) throw std::invalid_argument("Invalid UI row column count");
    next();
    ImGui::PushID(row_index_++);
    ui::ScopeExit pop{ [] { ImGui::PopID(); } };
    if (!ImGui::BeginTable("##row", columns, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoSavedSettings)) return;
    const auto previous = std::exchange(in_row_, true);
    ui::ScopeExit end{ [&] { in_row_ = previous; ImGui::EndTable(); } };
    draw(*this);
}

void UILayout::column(const Draw& draw) {
    next();
    const auto previous = std::exchange(in_row_, false);
    ImGui::BeginGroup();
    ui::ScopeExit end{ [&] { ImGui::EndGroup(); in_row_ = previous; } };
    draw(*this);
}

void UILayout::group(std::string_view id, const Draw& draw) {
    if (id.empty()) throw std::invalid_argument("A UI group needs a stable ID");
    column([&](UILayout& ui) {
        ImGui::PushID(id.data(), id.data() + id.size());
        ui::ScopeExit pop{ [] { ImGui::PopID(); } };
        draw(ui);
    });
}

void UILayout::enabled(bool enable, const Draw& draw) {
    // BeginDisabled(false) still pushes an ImGui scope. Color swatches would
    // use the saved disabled alpha even before it has ever been initialized.
    if (enable || !enabled_) return draw(*this);
    enabled_ = false;
    ImGui::BeginDisabled();
    ui::ScopeExit end{ [&] { ImGui::EndDisabled(); enabled_ = true; } };
    draw(*this);
}

bool UILayout::input_text(const char* id, std::string& value, float width) {
    next();
    ImGui::SetNextItemWidth(width);
    const bool changed = ImGui::InputText(id, &value);
    record(changed);
    return changed;
}

bool UILayout::button(const char* label, const char* tooltip) {
    next();
    const bool clicked = in_tools_ ? ui::icon_button(label) : ImGui::Button(label);
    if (tooltip) ImGui::SetItemTooltip("%s", tooltip);
    return clicked;
}

bool UILayout::primary_button(const char* label) {
    ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImGui::GetStyleColorVec4(ImGuiCol_SliderGrabActive));
    const bool clicked = button(label);
    ImGui::PopStyleColor(2);
    return clicked;
}

UIActions& UILayout::actions() const {
    if (!actions_) throw std::logic_error("This layout has no operator context");
    return *actions_;
}

bool UILayout::action(std::string_view id, bool icon_only) {
    return preset_action(id, icon_only, {});
}

bool UILayout::preset_action(std::string_view id, bool icon_only, OperatorPreset preset) {
    next();
    return actions_ && actions_->button(id, icon_only, std::move(preset));
}

void UILayout::record(bool changed) {
    if (!enabled_) return;
    edit_.began_ |= ImGui::IsItemActivated();
    edit_.active_ |= ImGui::IsItemActive();
    edit_.changed_ |= changed;
    edit_.ended_ |= ImGui::IsItemDeactivated();
    if ((ImGui::IsItemActive() || ImGui::IsItemDeactivated()) && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        // DragScalar and custom drawers do not all release their active ID on
        // Escape. Stop the drag even if the mouse button is still held.
        if (ImGui::IsItemActive()) ImGui::ClearActiveID();
        edit_.cancelled_ = edit_.ended_ = true;
        edit_.active_ = false;
    }
}

void UILayout::custom(const std::function<bool()>& draw) {
    // EndGroup forwards activation and deactivation from any child, including
    // an input followed by another widget in the same drawer.
    bool changed = false;
    column([&](UILayout&) { changed = draw(); });
    record(changed);
}

const reflect::TypeInfo& UILayout::type_of(reflect::ValueRef object) const {
    if (!types_) throw std::logic_error("Drawing properties requires a reflection registry");
    return types_->get(object.type());
}

void UILayout::properties(reflect::ValueRef object) {
    if (!enabled_) object = object.as_read_only();
    enabled(!object.read_only(), [&](UILayout&) {
        if (!registry_ || !registry_->draw_object(*this, object)) default_properties(object);
    });
}

void UILayout::default_properties(reflect::ValueRef object) {
    for (const auto& property: type_of(object).properties()) field(object, property, {});
}

void UILayout::prop(reflect::ValueRef object, std::string_view name, std::optional<reflect::Range> range) {
    field(object, type_of(object).get_property(name), range);
}

void UILayout::field(reflect::ValueRef object, const reflect::PropertyInfo& property, std::optional<reflect::Range> range) {
    const auto& attributes = property.attributes();
    if (attributes.has<reflect::Hidden>()) return;
    if (!range) {
        if (const auto* limits = attributes.find<reflect::Range>()) range = *limits;
    }
    next();
    if (!enabled_) object = object.as_read_only();
    const PropertyField field{ *this, *types_, property, property.bind(object), property_label(property.name(), attributes), range };
    ImGui::PushID(property.name().data(), property.name().data() + property.name().size());
    ui::ScopeExit pop{ [] { ImGui::PopID(); } };
    const auto previous = std::exchange(in_row_, false);
    ui::ScopeExit row{ [&] { in_row_ = previous; } };
    enabled(!field.value_.read_only(), [&](UILayout&) {
        const auto width = ImGui::GetContentRegionAvail().x;
        const auto split = std::min(width * 0.38f, ImGui::GetFontSize() * 10.0f);
        const auto gap = ImGui::GetStyle().ItemInnerSpacing.x;
        if (width < 15.0f * ImGui::GetFontSize()) {
            label(field.label_);
        } else {
            clipped_text(field.label_, split - gap);
            ImGui::SameLine(0, gap);
        }
        ImGui::PushItemWidth(-1.0f);
        ui::ScopeExit restore_width{ [] { ImGui::PopItemWidth(); } };
        custom([&] { return registry_ ? registry_->draw_property(object.type(), field) : field.draw_default(); });
    });
}

} // namespace editor
