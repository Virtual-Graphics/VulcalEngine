#include "vulcal_editor/plugins/console_plugin.h"

#include "vulcal_editor/core/editor_registry.h"
#include "vulcal_editor/ui/ui_scope.h"

#include <IconsLucide.h>
#include <algorithm>
#include <imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>
#include <spdlog/spdlog.h>
#include <stdexcept>
#include <utility>

namespace editor {
namespace {

struct Channel {
    const char* name_;
    const char* icon_;
    ImVec4 tint_;
    bool ConsoleState::*enabled_;
};

constexpr Channel channels[] = {
    { "Debug / Trace", ICON_LC_BUG, { 0.66f, 0.71f, 0.80f, 1 }, &ConsoleState::debug_ },
    { "Info", ICON_LC_INFO, { 0.43f, 0.72f, 1.0f, 1 }, &ConsoleState::info_ },
    { "Warnings", ICON_LC_TRIANGLE_ALERT, { 1.0f, 0.78f, 0.40f, 1 }, &ConsoleState::warnings_ },
    { "Errors / Critical", ICON_LC_CIRCLE_X, { 1.0f, 0.49f, 0.45f, 1 }, &ConsoleState::errors_ },
};

void draw_row(const ConsoleEntry& entry, bool timestamps, std::uint64_t& selection) {
    const auto& channel = channels[static_cast<std::size_t>(entry.group())];
    const float unit = ImGui::GetFontSize();
    ImGui::PushID(static_cast<int>(entry.id_));
    ui::ScopeExit pop{ [] { ImGui::PopID(); } };
    if (ImGui::Selectable("##entry", selection == entry.id_, 0, { 0, ImGui::GetFrameHeight() })) selection = entry.id_;
    const auto min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
    const float y = (min.y + max.y - unit) * 0.5f;
    float x = min.x + 0.55f * unit;
    auto* draw = ImGui::GetWindowDrawList();
    draw->PushDrawFlag(ImDrawFlags_TextNoPixelSnap, true);
    draw->AddText({ x + (unit - ImGui::CalcTextSize(channel.icon_).x) * 0.5f, y },
                  ImGui::GetColorU32(channel.tint_), channel.icon_);
    draw->PopDrawFlag();
    x += 1.65f * unit;
    if (timestamps && max.x - x > 15 * unit) {
        draw->AddText({ x, y }, ImGui::GetColorU32(ImGuiCol_TextDisabled), entry.time_.c_str());
        x += ImGui::CalcTextSize("00:00:00.000").x + unit;
    }
    const auto& text = entry.message_;
    const auto end = std::min(text.size(), text.find_first_of("\r\n"));
    const float right = max.x - unit * 0.5f;
    if (right > x) ImGui::RenderTextEllipsis(draw, { x, y }, { right, y + unit }, right,
                                             text.data(), text.data() + end, nullptr);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(40 * unit);
        ImGui::TextColored(channel.tint_, "%s   %s", channel.name_, entry.time_.c_str());
        ImGui::TextUnformatted(text.c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
    if (ImGui::BeginPopupContextItem("entry")) {
        ui::ScopeExit end_popup{ [] { ImGui::EndPopup(); } };
        selection = entry.id_;
        if (ImGui::MenuItem(ICON_LC_COPY "  Copy Entry")) ImGui::SetClipboardText(entry.text(timestamps).c_str());
    }
}

} // namespace

ConsolePlugin::ConsolePlugin() : ConsolePlugin(spdlog::default_logger()) {}

ConsolePlugin::ConsolePlugin(std::shared_ptr<spdlog::logger> logger) : logger_(std::move(logger)) {
    if (!logger_) throw std::invalid_argument("A console needs a logger");
    logger_->sinks().push_back(log_);
}

ConsolePlugin::~ConsolePlugin() { std::erase(logger_->sinks(), log_); }

void ConsolePlugin::register_editor(PluginRegistration& r) {
    using namespace vulcal::reflect;
    r.types().type<ConsolePreferences>("console.preferences")
        .property("max_entries", &ConsolePreferences::max_entries_, DisplayName{ "Maximum Log Entries" },
                  Range{ 64, 8192 }, Step{ 16 });
    r.preferences(preferences_, {
        .category_ = "Console", .title_ = "Log History", .icon_ = ICON_LC_SQUARE_TERMINAL,
        .description_ = "Keep the latest messages in memory. Lowering the limit immediately discards older entries.",
        .on_change_ = [this] { log_->set_capacity(preferences_.max_entries_); },
    }, [](const ConsolePreferences& p) {
        if (p.max_entries_ < 64 || p.max_entries_ > 8192) throw std::invalid_argument("Invalid console capacity");
    });
    r.types().type<ConsoleState>("console.state")
        .property("search", &ConsoleState::search_)
        .property("debug", &ConsoleState::debug_)
        .property("info", &ConsoleState::info_)
        .property("warnings", &ConsoleState::warnings_)
        .property("errors", &ConsoleState::errors_)
        .property("timestamps", &ConsoleState::timestamps_)
        .property("auto_scroll", &ConsoleState::auto_scroll_);
    r.workspace_state(state_);
    r.window({ .id_ = "console", .title_ = "Console", .dock_ = DockArea::Bottom,
               .icon_ = ICON_LC_SQUARE_TERMINAL, .default_open_ = false });
    r.toolbar("view.console", ToolbarGroup::Right);
    r.bind(ImGuiMod_Ctrl | ImGuiKey_GraveAccent, "view.console");
    r.panel({ "console.tools", "console", Region::Header, [this](UILayout& ui, const EditorContext& ctx) {
        draw_tools(ui, ctx);
    } });
    r.panel({ "console.messages", "console", Region::Content, [this](UILayout&, const EditorContext&) {
        draw_messages();
    } });
    const auto toggle = [&](const char* id, const char* label, const char* icon, bool ConsoleState::*field) {
        r.add_operator({ id, label, {}, [this, field](const EditorContext& ctx) {
            state_.*field = !(state_.*field);
            ctx.workspace().mark_dirty();
            return OperatorResult::Finished;
        }, [this, field](const EditorContext&) { return state_.*field; }, {}, icon });
    };
    toggle("console.timestamps", "Show Console Timestamps", ICON_LC_CLOCK, &ConsoleState::timestamps_);
    toggle("console.auto_scroll", "Auto-Scroll Console", ICON_LC_ARROW_DOWN_TO_LINE, &ConsoleState::auto_scroll_);
    r.add_operator({ "console.copy", "Copy Filtered Logs", [this](const EditorContext&) {
        return ImGui::GetCurrentContext() && !log_->visible(state_).empty();
    }, [this](const EditorContext&) {
        ImGui::SetClipboardText(log_->copy_text(state_).c_str());
        return OperatorResult::Finished;
    }, {}, "Copy all matching entries, including multiline messages.", ICON_LC_COPY });
    r.add_operator({ "console.clear", "Clear Console", [this](const EditorContext&) { return !log_->empty(); },
        [this](const EditorContext&) {
            log_->clear();
            selected_ = 0;
            return OperatorResult::Finished;
        }, {}, "Clear the session log in every workspace. Log files are not affected.", ICON_LC_TRASH_2 });
}

void ConsolePlugin::draw_tools(UILayout& ui, const EditorContext& ctx) {
    const float unit = ImGui::GetFontSize(), gap = ImGui::GetStyle().ItemSpacing.x;
    const float icon = ImGui::GetFrameHeight();
    const float width = ImGui::GetContentRegionAvail().x;
    const float start = ImGui::GetCursorPosX();
    const float chip = ImGui::CalcTextSize(ICON_LC_BUG " 0000").x + 2 * ImGui::GetStyle().FramePadding.x;
    const float tools = 4 * (chip + gap) + 4 * (icon + gap);
    const bool wrap = width < tools + 9 * unit;
    const auto next = [&](float size) {
        if (ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x + gap + size <= start + width) ui.same_line();
    };
    ImGui::SetNextItemWidth(wrap ? -1 : width - tools);
    bool changed = ImGui::InputTextWithHint("##search", ICON_LC_SEARCH "  Search logs...", &state_.search_,
                                           ImGuiInputTextFlags_EscapeClearsAll);
    ImGui::SetItemTooltip("Filter messages  |  Esc clears the search");
    for (std::size_t i = 0; i < std::size(channels); ++i) {
        const auto& channel = channels[i];
        auto& enabled = state_.*channel.enabled_;
        const auto count = log_->count(static_cast<ConsoleGroup>(i));
        const auto label = std::string(channel.icon_) + " " + std::to_string(count) + "###" + channel.name_;
        next(chip);
        ImGui::PushStyleColor(ImGuiCol_Text, enabled ? channel.tint_ : ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(enabled ? ImGuiCol_Button : ImGuiCol_FrameBg));
        if (ImGui::Button(label.c_str(), { chip, icon })) {
            enabled = !enabled;
            changed = true;
        }
        ImGui::PopStyleColor(2);
        ImGui::SetItemTooltip("%s: %zu  |  Click to %s", channel.name_, count, enabled ? "hide" : "show");
    }
    for (const auto* action: { "console.timestamps", "console.auto_scroll", "console.copy", "console.clear" }) {
        next(icon);
        ui.action(action, true);
    }
    if (changed) ctx.workspace().mark_dirty();
}

void ConsolePlugin::draw_messages() {
    const bool visible = ImGui::BeginChild("##messages", {}, ImGuiChildFlags_None, ImGuiWindowFlags_NoSavedSettings);
    ui::ScopeExit end{ [] { ImGui::EndChild(); } };
    if (!visible) return;
    const auto& rows = log_->visible(state_);
    if (rows.empty()) {
        ImGui::TextDisabled("%s", log_->empty() ? "No messages yet." : "No messages match the current filters.");
        last_visible_ = 0;
        following_ = false;
        return;
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_C) && selected_) {
        const auto it = std::ranges::find(rows, selected_, &ConsoleEntry::id_);
        if (it != rows.end()) ImGui::SetClipboardText((*it)->text(state_.timestamps_).c_str());
    }
    const bool at_bottom = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1;
    const bool follow = state_.auto_scroll_ && (!following_ || ImGui::IsWindowAppearing() ||
        (at_bottom && last_visible_ != rows.back()->id_));
    following_ = state_.auto_scroll_;
    last_visible_ = rows.back()->id_;
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(rows.size()), ImGui::GetFrameHeightWithSpacing());
    while (clipper.Step()) {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) draw_row(*rows[i], state_.timestamps_, selected_);
    }
    if (follow) ImGui::SetScrollY(ImGui::GetCursorPosY());
}

} // namespace editor
