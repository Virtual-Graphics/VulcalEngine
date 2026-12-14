#include "vulcal_editor/plugins/preferences_plugin.h"

#include "vulcal_editor/core/editor_registry.h"
#include "vulcal_editor/ui/operator_ui.h"
#include "vulcal_editor/ui/ui_layout.h"
#include "vulcal_editor/ui/ui_scope.h"

#include <IconsLucide.h>
#include <algorithm>
#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

namespace editor {
namespace {

bool matches(std::string_view text, std::string_view query) {
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c; };
    return std::search(text.begin(), text.end(), query.begin(), query.end(),
        [&](char a, char b) { return lower(a) == lower(b); }) != text.end();
}

void save_status(const Preferences& prefs) {
    ImGui::AlignTextToFramePadding();
    if (!prefs.persistent()) ImGui::TextDisabled(ICON_LC_INFO "  In memory only");
    else if (prefs.save_failed()) ImGui::TextColored({ 1, 0.65f, 0.37f, 1 }, ICON_LC_TRIANGLE_ALERT "  Save failed; retrying");
    else if (prefs.dirty()) ImGui::TextDisabled(ICON_LC_CLOCK "  Save pending");
    else ImGui::TextDisabled(ICON_LC_CIRCLE_CHECK "  Saved");
}

} // namespace

void PreferencesPlugin::register_editor(PluginRegistration& r) {
    r.add_operator({ .id_ = command, .label_ = "Preferences...",
        .execute_ = [this](const EditorContext&) {
            open_ = focus_ = true;
            return OperatorResult::Finished;
        }, .description_ = "Edit user settings for all projects and workspaces.", .icon_ = ICON_LC_SETTINGS });
    r.menu("Edit", command, true);
    r.bind(ImGuiMod_Ctrl | ImGuiKey_Comma, command);
    r.frame_hooks({
        .tool_windows_ = [this](const EditorContext& ctx) { draw(ctx); },
        .input_ = [this](const EditorContext&, float, SDL_Window*) { return focused_; },
    });
}

void PreferencesPlugin::draw(const EditorContext& ctx) {
    const bool was_focused = std::exchange(focused_, false);
    if (!open_) return;
    const auto* viewport = ImGui::GetMainViewport();
    const float unit = ImGui::GetFontSize();
    const auto size = viewport->WorkSize;
    // ImGui normally leaves only a title bar corner visible after a resize.
    // Keep both the search field and the footer reachable on compact displays.
    const bool shrunk = size.x < work_width_ || size.y < work_height_;
    work_width_ = size.x;
    work_height_ = size.y;
    ImGui::SetNextWindowPos(viewport->GetWorkCenter(), shrunk ? ImGuiCond_Always : ImGuiCond_Appearing, { 0.5f, 0.5f });
    ImGui::SetNextWindowSize({ 48 * unit, 26 * unit }, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints({ std::min(size.x, 21 * unit), std::min(size.y, 15 * unit) }, size);
    if (std::exchange(focus_, false) || (shrunk && was_focused)) ImGui::SetNextWindowFocus();
    UIActions actions(ctx.operators(), ctx);
    {
        const bool visible = ImGui::Begin(ICON_LC_SETTINGS "  Preferences###editor.preferences", &open_,
            ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse);
        ui::ScopeExit end{ [] { ImGui::End(); } };
        if (!visible || !open_) return;
        focused_ = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
        const bool escape = focused_ && !ImGui::IsAnyItemActive() && ImGui::IsKeyPressed(ImGuiKey_Escape, false) &&
            !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
        if (escape) open_ = false;
        else contents(actions);
    }
    actions.execute_pending();
}

void PreferencesPlugin::contents(UIActions& actions) {
    const float unit = ImGui::GetFontSize();
    const auto gap = ImGui::GetStyle().ItemSpacing;
    const bool compact = ImGui::GetContentRegionAvail().x < 35 * unit;
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##search", ICON_LC_SEARCH "  Search preferences...", &search_, ImGuiInputTextFlags_EscapeClearsAll);
    std::vector<const PreferenceOptions*> categories;
    std::vector<const Preferences::Section*> results;
    for (const auto& section: preferences_.sections_) {
        const auto& binding = *section.binding_;
        const auto& options = binding.options_;
        const auto& type = section.types_->get(binding.read_().type());
        if (!search_.empty() && !matches(options.category_, search_) && !matches(options.title_, search_) &&
            !matches(section.id_, search_) && !matches(options.description_, search_) &&
            std::ranges::none_of(type.properties(), [&](const vulcal::reflect::PropertyInfo& prop) {
                return !prop.attributes().has<vulcal::reflect::Hidden>() &&
                    (matches(prop.name(), search_) || matches(property_label(prop.name(), prop.attributes()), search_));
            })) continue;
        results.push_back(&section);
        if (std::ranges::find(categories, options.category_, &PreferenceOptions::category_) == categories.end())
            categories.push_back(&options);
    }
    if (!categories.empty() && std::ranges::find(categories, category_, &PreferenceOptions::category_) == categories.end())
        category_ = categories.front()->category_;
    const auto list = [&] {
        for (const auto* page: categories) {
            const auto label = (page->icon_.empty() ? ICON_LC_SLIDERS_HORIZONTAL : page->icon_) + ("   " + page->category_);
            if (ImGui::Selectable(label.c_str(), page->category_ == category_, 0, { 0, 1.8f * unit }))
                category_ = page->category_;
        }
    };
    if (compact && !categories.empty()) {
        ImGui::SetNextItemWidth(-1);
        if (ImGui::BeginCombo("##categories", category_.c_str())) {
            ui::ScopeExit end{ [] { ImGui::EndCombo(); } };
            list();
        }
    }
    const float height = std::max(unit, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeight() - 2 * gap.y - 1);
    constexpr auto flags = ImGuiWindowFlags_NoSavedSettings;
    if (!compact) {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::GetStyleColorVec4(ImGuiCol_MenuBarBg));
        const bool visible = ImGui::BeginChild("##categories", { 12 * unit, height }, ImGuiChildFlags_AlwaysUseWindowPadding, flags);
        ImGui::PopStyleColor();
        if (visible) {
            ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign, { 0.0f, 0.5f });
            list();
            ImGui::PopStyleVar();
        }
        ImGui::EndChild();
        ImGui::SameLine();
    }
    {
        ImGui::PushID(category_.c_str());
        ui::ScopeExit pop{ [] { ImGui::PopID(); } };
        const bool visible = ImGui::BeginChild("##sections", { 0, height }, ImGuiChildFlags_AlwaysUseWindowPadding, flags);
        ui::ScopeExit end{ [] { ImGui::EndChild(); } };
        if (visible) {
            if (results.empty()) ImGui::TextDisabled("No matching preferences.");
            for (const auto* section: results) {
                if (section->binding_->options_.category_ == category_) draw_section(*section, actions);
            }
        }
    }
    ImGui::Separator();
    save_status(preferences_);
    const float button = unit * 5;
    ImGui::SameLine(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - button);
    if (ImGui::Button("Close", { button, 0 })) open_ = false;
}

void PreferencesPlugin::draw_section(const Preferences::Section& section, UIActions& actions) {
    const auto& binding = *section.binding_;
    const auto& info = binding.options_;
    ImGui::PushID(section.id_.data(), section.id_.data() + section.id_.size());
    ui::ScopeExit pop{ [] { ImGui::PopID(); } };
    ImGui::SeparatorText(info.title_.c_str());
    UILayout ui(*section.types_, actions);
    if (!info.description_.empty()) ui.hint(info.description_);
    ImGui::Spacing();
    if (binding.protected_) {
        ui.hint("Saved data is incompatible. Defaults are in use. Reset to replace the saved section.");
    } else {
        preferences_.edit(section, [&](vulcal::reflect::ValueRef draft) {
            ui.properties(draft);
            return ui.changed();
        });
    }
    ImGui::Spacing();
    if (ui.button(ICON_LC_ROTATE_CCW "  Reset Section", "Restore this plugin's defaults in every workspace")) {
        if (binding.protected_) ImGui::OpenPopup("Replace saved settings?");
        else preferences_.reset(section.id_);
    }
    if (ImGui::BeginPopup("Replace saved settings?")) {
        ui::ScopeExit end{ [] { ImGui::EndPopup(); } };
        if (ImGui::MenuItem("Replace incompatible data with defaults")) preferences_.reset(section.id_);
    }
    ImGui::Spacing();
}

} // namespace editor
