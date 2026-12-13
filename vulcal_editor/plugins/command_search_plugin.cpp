#include "vulcal_editor/plugins/command_search.h"
#include "vulcal_editor/core/editor_registry.h"
#include "vulcal_editor/ui/ui_scope.h"

#include <IconsLucide.h>
#include <algorithm>
#include <imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>

namespace editor {
namespace {

using command_search::Match;

struct SearchDraft {
    std::string query_;
    std::string selected_;
    std::uint64_t revision_ = 0;
};

int navigate(const std::vector<Match>& matches, std::string_view selected, int step) {
    const int count = static_cast<int>(matches.size());
    int index = 0;
    while (index < count && matches[index].op_->id_ != selected) ++index;
    if (index == count) index = step < 0 ? 0 : -1;
    else if (step == 0 && matches[index].state_.enabled_) return index;
    for (int i = 0; i < count; ++i) {
        index = (index + (step < 0 ? -1 : 1) + count) % count;
        if (matches[index].state_.enabled_) return index;
    }
    return -1;
}

void row_text(std::string_view text, float x, float end, float y, ImGuiCol color) {
    if (x >= end || text.empty()) return;
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(color));
    ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), { x, y }, { end, y + ImGui::GetFontSize() }, end,
                              text.data(), text.data() + text.size(), nullptr);
    ImGui::PopStyleColor();
}

bool draw_match(const EditorRegistry& registry, const Match& item, bool selected, bool scroll) {
    const auto& op = *item.op_;
    const auto& state = item.state_;
    const float unit = ImGui::GetFontSize();
    ImGui::PushID(op.id_.c_str());
    ImGui::BeginDisabled(!state.enabled_);
    const bool clicked = ImGui::Selectable("##result", selected, ImGuiSelectableFlags_NoAutoClosePopups,
                                           { 0, ImGui::GetFrameHeight() + 2 });
    if (scroll) ImGui::ScrollToItem(ImGuiScrollFlags_KeepVisibleEdgeY);
    if (ImGui::IsItemVisible()) {
        const auto min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
        const float y = (min.y + max.y - unit) * 0.5f;
        const float x = min.x + unit * 0.65f;
        const float right = max.x - unit * 0.65f;
        const auto muted = selected ? ImGuiCol_Text : ImGuiCol_TextDisabled;
        const char* icon = op.icon_.empty() ? ICON_LC_CHEVRON_RIGHT : op.icon_.c_str();
        auto* draw = ImGui::GetWindowDrawList();
        draw->PushDrawFlag(ImDrawFlags_TextNoPixelSnap, true);
        draw->AddText({ x + (unit - ImGui::CalcTextSize(icon).x) * 0.5f, y }, ImGui::GetColorU32(muted), icon);
        // Reserve the same columns on every row, including unchecked commands without shortcuts.
        float end = right;
        if (right - x > 19 * unit) {
            end -= 7 * unit;
            if (const auto chord = registry.shortcut(op.id_)) {
                const auto* shortcut = ImGui::GetKeyChordName(chord);
                const float start = std::max(end, right - ImGui::CalcTextSize(shortcut).x);
                row_text(shortcut, start, right, y, muted);
            }
        }
        end -= unit;
        if (state.checked_) draw->AddText({ end, y }, ImGui::GetColorU32(ImGuiCol_CheckMark), ICON_LC_CHECK);
        draw->PopDrawFlag();
        if (right - x > 28 * unit) {
            end -= 7 * unit;
            row_text(item.category_, end, end + 6.5f * unit, y, muted);
        }
        row_text(state.label_, x + 1.75f * unit, end - 0.5f * unit, y, ImGuiCol_Text);
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(22 * unit);
        ImGui::TextUnformatted(state.label_.c_str());
        ImGui::TextDisabled("%s", op.id_.c_str());
        if (!op.description_.empty()) ImGui::TextUnformatted(op.description_.c_str());
        if (!state.failure_.empty()) ImGui::TextUnformatted(state.failure_.c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
    ImGui::PopID();
    return clicked;
}

void draw_search(UILayout& ui, const EditorContext& ctx, SearchDraft& draft) {
    const auto& registry = ctx.operators();
    const float unit = ImGui::GetFontSize();
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_CheckMark), ICON_LC_SEARCH);
    ImGui::SameLine();
    if (ImGui::IsWindowAppearing() || (!ImGui::IsAnyItemActive() && !ImGui::IsMouseDown(0)))
        ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(-1);
    const bool edited = ImGui::InputTextWithHint("##query", "Search commands by name or ID...", &draft.query_);
    const bool focus = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    const int step = !focus ? 0 : ImGui::IsKeyPressed(ImGuiKey_DownArrow) - ImGui::IsKeyPressed(ImGuiKey_UpArrow);
    const auto matches = command_search::search(ctx, draft.query_);
    const bool refreshed = draft.revision_ != registry.revision();
    draft.revision_ = registry.revision();
    if (edited) draft.selected_.clear();
    const int index = navigate(matches, draft.selected_, step);
    const bool changed = index >= 0 && matches[index].op_->id_ != draft.selected_;
    draft.selected_ = index >= 0 ? matches[index].op_->id_ : std::string{};
    // Never accept Enter for a different row (including a same-ID replacement)
    // until the refreshed selection has actually been shown.
    if (focus && !refreshed && !changed && index >= 0 &&
        (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)))
        ui.actions().defer(draft.selected_, ctx.target_entity());

    ui.separator();
    const auto rows = std::clamp<std::size_t>(matches.size(), 1, 9);
    const float height = std::min(ImGui::GetMainViewport()->WorkSize.y * 0.5f, rows * (ImGui::GetFrameHeightWithSpacing() + 2));
    {
        const bool visible = ImGui::BeginChild("##commands", { 0, height }, ImGuiChildFlags_NavFlattened);
        ui::ScopeExit end{ [] { ImGui::EndChild(); } };
        if (visible) {
            if (edited || refreshed) ImGui::SetScrollY(0);
            if (matches.empty()) {
                ImGui::AlignTextToFramePadding();
                ui.hint(ICON_LC_SEARCH_X "  No matching commands");
            }
            ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
            ImGui::PushID(static_cast<int>(draft.revision_));
            for (int i = 0; i < static_cast<int>(matches.size()); ++i) {
                const auto& match = matches[i];
                const auto& id = match.op_->id_;
                if (draw_match(registry, match, i == index, i == index && (changed || refreshed)))
                    ui.actions().defer(id, ctx.target_entity());
            }
            ImGui::PopID();
            ImGui::PopItemFlag();
        }
    }
    ui.separator();
    const auto width = ImGui::GetContentRegionAvail().x;
    ui.hint(width > 19 * unit ? ICON_LC_ARROW_UP_DOWN "  Navigate      " ICON_LC_CORNER_DOWN_LEFT "  Run      Esc  Close"
                              : "Enter  Run     Esc  Close");
    if (width > 25 * unit) {
        const auto count = std::to_string(matches.size()) + (matches.size() == 1 ? " result" : " results");
        ImGui::SameLine(width - ImGui::CalcTextSize(count.c_str()).x + ImGui::GetStyle().WindowPadding.x);
        ui.hint(count);
    }
}

} // namespace

void CommandSearchPlugin::register_editor(PluginRegistration& r) {
    r.add_operator<SearchDraft>({ .id_ = command, .label_ = "Command Search",
        .description_ = "Find and run a registered editor command", .icon_ = ICON_LC_SEARCH,
        .invoke_ = Invoke::ActionMenu, .draw_ = draw_search });
    r.menu("Edit", command, true);
    r.bind(ImGuiKey_F3, command);
}

} // namespace editor
