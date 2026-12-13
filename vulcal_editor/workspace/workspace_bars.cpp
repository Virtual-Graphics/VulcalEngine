#include "vulcal_editor/workspace/workspace_bars.h"

#include "vulcal_editor/core/editor_registry.h"
#include "vulcal_editor/ui/editor_style.h"
#include "vulcal_editor/ui/operator_ui.h"
#include "vulcal_editor/ui/ui_scope.h"

#include <IconsLucide.h>
#include <algorithm>
#include <cmath>
#include <imgui_internal.h>

namespace editor {
namespace {

constexpr auto bar_flags = ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
                           ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNavFocus |
                           ImGuiWindowFlags_NoBringToFrontOnFocus;
constexpr ImVec4 green{ 0.39f, 0.86f, 0.63f, 1 };
constexpr ImVec4 red{ 1.0f, 0.49f, 0.47f, 1 };

float button_width(const OperatorInfo& op, ToolbarStyle style, bool compact) {
    if (!op.icon_.empty() && (style == ToolbarStyle::Icon || compact)) return ImGui::GetFrameHeight();
    const auto label = op.icon_.empty() ? op.label_ : op.icon_ + " " + op.label_;
    return ImGui::CalcTextSize(label.c_str()).x + ImGui::GetStyle().FramePadding.x * 2;
}

void toolbar_contents(const EditorRegistry& registry, UIActions& actions) {
    const auto start = ImGui::GetCursorPos();
    const auto width = ImGui::GetContentRegionAvail().x;
    const auto gap = ImGui::GetStyle().ItemSpacing.x;
    const auto items = registry.toolbar();
    auto measure = [&](ToolbarGroup group, bool compact) {
        float size = 0;
        for (const auto& item: items) {
            if (item.group_ == group) size += button_width(*registry.find(item.operator_id_), item.style_, compact) + gap;
        }
        return std::max(0.0f, size - gap);
    };
    using enum ToolbarGroup;
    const bool compact = 2 * std::max(measure(Left, false), measure(Right, false)) + measure(Center, false) + 4 * gap > width;
    const auto center = measure(Center, compact);
    const auto right = measure(Right, compact);
    const bool overflow = 2 * std::max(measure(Left, compact), right) + center + 4 * gap > width;
    const bool collapse_center = overflow && center + 2 * (ImGui::GetFrameHeight() + gap) > width;
    // Keep transport centered even if plugins add many side tools. Every command
    // remains reachable in the overflow popup on narrow workspaces.
    for (auto group: { Left, Center, Right }) {
        if (overflow && (group != Center || collapse_center)) continue;
        float x = start.x + (group == Left ? 0 : group == Center ? std::floor((width - center) / 2) : width - right);
        for (const auto& item: items) {
            if (item.group_ != group) continue;
            const bool tint = item.style_ == ToolbarStyle::Positive || item.style_ == ToolbarStyle::Destructive;
            if (tint) ImGui::PushStyleColor(ImGuiCol_Text, item.style_ == ToolbarStyle::Positive ? green : red);
            ImGui::SetCursorPos({ x, start.y });
            actions.button(item.operator_id_, compact || item.style_ == ToolbarStyle::Icon);
            if (tint) ImGui::PopStyleColor();
            x += ImGui::GetItemRectSize().x + gap;
        }
    }
    if (!overflow) return;
    ImGui::SetCursorPos(start);
    if (ui::icon_button(ICON_LC_ELLIPSIS "##more")) ImGui::OpenPopup("MoreTools");
    ImGui::SetItemTooltip("More tools");
    if (ImGui::BeginPopup("MoreTools")) {
        for (const auto& item: items) {
            if ((item.group_ != Center || collapse_center) && actions.button(item.operator_id_)) ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

} // namespace

void draw_toolbar(const EditorRegistry& registry, const EditorContext& context) {
    if (registry.toolbar().empty()) return;
    UIActions requests(registry, context);
    {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { 9, 5 });
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, { 9, 6 });
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, { 4, 4 });
        ui::ScopeExit styles{ [] { ImGui::PopStyleVar(3); } };
        const bool visible = ImGui::BeginViewportSideBar("##EditorToolbar", ImGui::GetMainViewport(), ImGuiDir_Up,
                                                       ImGui::GetFrameHeight() + 10, bar_flags);
        ui::ScopeExit end{ [] { ImGui::End(); } };
        if (visible) toolbar_contents(registry, requests);
    }
    requests.execute_pending();
}

void draw_status_bar(const EditorContext& context) {
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::GetStyleColorVec4(ImGuiCol_MenuBarBg));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { 10, 4 });
    const bool visible = ImGui::BeginViewportSideBar("##EditorStatus", ImGui::GetMainViewport(), ImGuiDir_Down,
                                                   ImGui::GetTextLineHeight() + 8, bar_flags);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    ui::ScopeExit end{ [] { ImGui::End(); } };
    if (!visible) return;
    auto& session = context.session();
    const auto font = ImGui::GetFontSize();
    const auto width = ImGui::GetContentRegionAvail().x;
    if (context.document().history_faulted()) {
        ImGui::TextColored({ 1, 0.5f, 0.42f, 1 }, ICON_LC_TRIANGLE_ALERT "  Edit recovery failed. Reopen the scene or start a new one.");
        return;
    }
    if (session.playing()) ImGui::TextColored(green, ICON_LC_PLAY "  Playing");
    else if (context.document().scene_dirty()) ImGui::TextColored({ 1, 0.76f, 0.38f, 1 }, ICON_LC_FILE_PEN_LINE "  Unsaved");
    else ImGui::TextDisabled(ICON_LC_CIRCLE_CHECK "  Ready");
    if (width < 17 * font) return;
    const float fps = ImGui::GetIO().Framerate;
    char stats[96];
    ImFormatString(stats, sizeof(stats), ICON_LC_ACTIVITY "  %.1f FPS     %.1f ms", fps, fps > 0 ? 1000.0f / fps : 0);
    const auto right = ImGui::GetWindowWidth() - ImGui::CalcTextSize(stats).x - ImGui::GetStyle().WindowPadding.x;
    if (session.has_scene() && width > 28 * font) {
        const auto count = session.scene().registry().view<vulcal::scene::TagComponent>().size();
        ImGui::SameLine(0, 1.5f * font);
        ImGui::TextDisabled(ICON_LC_BOXES "  %zu %s", static_cast<std::size_t>(count), count == 1 ? "entity" : "entities");
        if (const auto selected = session.selected_entity(); selected && width > 36 * font) {
            ImGui::SameLine(0, 1.5f * font);
            const auto& name = selected.get_component<vulcal::scene::TagComponent>().name_;
            const auto pos = ImGui::GetCursorScreenPos();
            const auto limit = ImGui::GetWindowPos().x + right - font;
            const auto label = ICON_LC_MOUSE_POINTER_2 "  " + name;
            ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), pos, { limit, pos.y + font }, limit,
                                      label.c_str(), label.c_str() + label.size(), nullptr);
        }
    }
    ImGui::SameLine(right);
    ImGui::TextDisabled("%s", stats);
}

} // namespace editor
