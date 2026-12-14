#include "vulcal_editor/workspace/workspace.h"
#include "vulcal_editor/workspace/workspace_bars.h"

#include "vulcal_editor/core/editor_registry.h"
#include "vulcal_editor/ui/operator_ui.h"
#include "vulcal_editor/ui/ui_layout.h"
#include "vulcal_editor/ui/ui_scope.h"

#include <algorithm>
#include <imgui_internal.h>
#include <vector>

namespace editor {
namespace {

// Preserve dock positions from before tab titles gained icons and stable IDs.
void migrate_window(const WindowDefinition& window) {
    if (window.legacy_name_.empty()) return;
    const auto* previous = ImGui::FindWindowSettingsByID(ImHashStr(window.legacy_name_.c_str()));
    if (!previous) return;
    const auto name = window.name();
    if (previous->ID == ImHashStr(name.c_str())) return;
    if (!ImGui::FindWindowSettingsByID(ImHashStr(name.c_str()))) {
        const auto saved = *previous; // Creating settings can reallocate the store.
        auto* current = ImGui::CreateNewWindowSettings(name.c_str());
        const auto id = current->ID;
        *current = saved;
        current->ID = id;
        if (auto* node = ImGui::DockBuilderGetNode(saved.DockId); node && node->SelectedTabId == saved.ID)
            node->SelectedTabId = id;
    }
    ImGui::ClearWindowSettings(window.legacy_name_.c_str());
}

// Installing tools into an older layout must not rebuild the user's dock tree.
// Reuse an existing lower dock, or split just the central leaf once. A saved
// floating placement (DockId == 0) is intentional and wins over the default.
void dock_bottom_tools(const EditorRegistry& registry, ImGuiID space, ImGuiID center) {
    ImGuiID bottom = 0;
    std::vector<std::string> missing;
    for (const auto* window: registry.windows()) {
        if (window->dock_ != DockArea::Bottom) continue;
        const auto name = window->name();
        const auto id = ImHashStr(name.c_str());
        const auto* live = ImGui::FindWindowByID(id);
        const auto* saved = ImGui::FindWindowSettingsByID(id);
        const auto dock = live ? live->DockId : saved ? saved->DockId : 0;
        if (dock && ImGui::DockBuilderGetNode(dock)) {
            if (!bottom) bottom = dock;
        } else if (!saved || (saved->DockId == 0 && saved->Size.x == 0)) {
            // Reset can leave an empty settings entry for a previously unloaded tool.
            missing.push_back(name);
        }
    }
    if (missing.empty()) return;
    if (!bottom) bottom = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.28f, nullptr, nullptr);
    for (const auto& name: missing) ImGui::DockBuilderDockWindow(name.c_str(), bottom);
    ImGui::DockBuilderFinish(space);
}

void draw_panel(const PanelDefinition& panel, const EditorContext& context, UIActions& requests, bool read_only) {
    if (panel.poll_ && !panel.poll_(context)) return;
    ImGui::PushID(panel.id_.c_str());
    ui::ScopeExit pop{ [] { ImGui::PopID(); } };
    if (!panel.title_.empty() && !ImGui::CollapsingHeader((panel.title_ + "###section").c_str(),
            panel.default_open_ ? ImGuiTreeNodeFlags_DefaultOpen : 0)) return;
    UILayout ui(context.session().schema().registry(), requests);
    ui.enabled(!read_only, [&](UILayout& layout) { panel.draw_(layout, context); });
}

void draw_regions(const EditorRegistry& registry, const WindowDefinition& window,
                  const EditorContext& context, UIActions& requests) {
    const bool read_only = window.read_only_on_play_ && (context.session().playing() || context.document().history_faulted());
    for (const auto region: { Region::Header, Region::Content, Region::Footer }) {
        for (const auto* panel: registry.panels()) {
            if (panel->window_ == window.id_ && panel->region_ == region) draw_panel(*panel, context, requests, read_only);
        }
    }
    if (window.background_) {
        UILayout ui(context.session().schema().registry(), requests);
        ui.enabled(!read_only, [&](UILayout& layout) { window.background_(layout, context); });
    }
}

constexpr auto canvas_flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;

} // namespace

std::string WindowDefinition::name() const {
    return (icon_.empty() ? title_ : icon_ + "  " + title_) + "###window." + id_;
}

bool Workspace::is_open(std::string_view id) const {
    const auto* window = registry_.find_window(id);
    if (!window) return false;
    const auto it = current_.visibility_.find(id);
    return it == current_.visibility_.end() ? window->default_open_ : it->second;
}

void Workspace::set_open(std::string_view id, bool open) {
    const auto* window = registry_.find_window(id);
    if (!window) throw std::invalid_argument("Unknown editor window: " + std::string(id));
    if (is_open(id) == open) return;
    current_.visibility_[window->id_] = open;
    mark_dirty();
}

void Workspace::reset_layout() {
    current_.visibility_.clear();
    reset_ = true;
    mark_dirty();
}

void Workspace::dock_windows(bool compact) {
    const auto* viewport = ImGui::GetMainViewport();
    const auto dockspace = ImGui::GetID("EditorDockSpace");
    for (const auto* window: registry_.windows()) migrate_window(*window);
    if (reset_ || !ImGui::DockBuilderGetNode(dockspace)) {
        ImGui::DockBuilderRemoveNode(dockspace);
        ImGui::DockBuilderAddNode(dockspace, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(dockspace, viewport->WorkSize);
        ImGuiID center = dockspace;
        ImGuiID bottom = 0;
        if (std::ranges::any_of(registry_.windows(), [](auto* window) { return window->dock_ == DockArea::Bottom; }))
            bottom = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.28f, nullptr, &center);
        const auto left = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.18f, nullptr, &center);
        const auto right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.28f, nullptr, &center);
        for (const auto* window: registry_.windows()) {
            const auto name = window->name();
            switch (window->dock_) {
                case DockArea::Left: ImGui::DockBuilderDockWindow(name.c_str(), left); break;
                case DockArea::Right: ImGui::DockBuilderDockWindow(name.c_str(), right); break;
                case DockArea::Center: ImGui::DockBuilderDockWindow(name.c_str(), center); break;
                case DockArea::Bottom: ImGui::DockBuilderDockWindow(name.c_str(), bottom); break;
                case DockArea::Floating:
                    if (reset_) ImGui::ClearWindowSettings(name.c_str());
                    break;
            }
        }
        ImGui::DockBuilderFinish(dockspace);
        reset_ = false;
        dock_revision_ = registry_.revision();
    } else if (!compact && dock_revision_ != registry_.revision()) {
        // ImGui resolves CentralNode on the first DockSpace after loading settings.
        if (const auto* central = ImGui::DockBuilderGetCentralNode(dockspace)) {
            dock_bottom_tools(registry_, dockspace, central->ID);
            dock_revision_ = registry_.revision();
        }
    }
    if (compact) ImGui::DockSpace(dockspace, {}, ImGuiDockNodeFlags_KeepAliveOnly);
    else ImGui::DockSpaceOverViewport(dockspace, viewport);
}

void Workspace::draw_window(std::string_view id) {
    if (!is_open(id)) return;
    EditorRegistry::DispatchScope guard(registry_.dispatch_depth_);
    const auto& window = *registry_.find_window(id);
    const auto name = window.name();
    // Late plugins join an existing dock on first use, never disturbing a saved layout.
    if (window.dock_ != DockArea::Floating && !ImGui::FindWindowByName(name.c_str()) &&
        !ImGui::FindWindowSettingsByID(ImHashStr(name.c_str()))) {
        for (const auto* peer: registry_.windows()) {
            if (peer == &window || peer->dock_ != window.dock_) continue;
            const auto peer_id = ImHashStr(peer->name().c_str());
            const auto* anchor = ImGui::FindWindowByID(peer_id);
            const auto* saved = ImGui::FindWindowSettingsByID(peer_id);
            const auto dock = anchor ? anchor->DockId : saved ? saved->DockId : 0;
            if (!dock || !ImGui::DockBuilderGetNode(dock)) continue;
            ImGui::SetNextWindowDockID(dock, ImGuiCond_FirstUseEver);
            break;
        }
    }
    const auto context = registry_.context(registry_.session_.selected_entity());
    UIActions requests(registry_, context);
    bool open = true;
    {
        if (window.dock_ == DockArea::Floating) ImGui::SetNextWindowSize({ 350, 420 }, ImGuiCond_FirstUseEver);
        if (window.canvas_) ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{ 0, 0 });
        const auto flags = window.canvas_ ? canvas_flags : 0;
        const bool visible = ImGui::Begin(name.c_str(), &open, flags);
        if (window.canvas_) ImGui::PopStyleVar();
        ui::ScopeExit end{ [] { ImGui::End(); } };
        if (!open) set_open(id, false);
        if (!visible || !open) return;
        draw_regions(registry_, window, context, requests);
    }
    requests.execute_pending();
}

// Use independent, unsaved tab content on small displays. Do not resize, undock
// or rename any of the user's regular windows just to fit the smaller surface.
void Workspace::draw_compact() {
    const auto context = registry_.context(registry_.session_.selected_entity());
    UIActions requests(registry_, context);
    {
        const auto* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->WorkPos);
        ImGui::SetNextWindowSize(viewport->WorkSize);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { 0, 0 });
        const bool visible = ImGui::Begin("##CompactWorkspace", nullptr, ImGuiWindowFlags_NoDecoration |
            ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoBringToFrontOnFocus);
        ImGui::PopStyleVar();
        ui::ScopeExit end{ [] { ImGui::End(); } };
        if (!visible || !ImGui::BeginTabBar("##windows", ImGuiTabBarFlags_FittingPolicyScroll |
                                                        ImGuiTabBarFlags_AutoSelectNewTabs)) return;
        ui::ScopeExit tabs{ [] { ImGui::EndTabBar(); } };
        for (const auto* window: registry_.windows()) {
            if (!is_open(window->id_)) continue;
            bool open = true;
            const bool selected = ImGui::BeginTabItem(window->name().c_str(), &open);
            if (!open) set_open(window->id_, false);
            if (!selected) continue;
            ui::ScopeExit tab{ [] { ImGui::EndTabItem(); } };
            const auto padding = window->canvas_ ? 0 : ImGuiChildFlags_AlwaysUseWindowPadding;
            const bool show = ImGui::BeginChild("##body", {}, padding, window->canvas_ ? canvas_flags : 0);
            ui::ScopeExit child{ [] { ImGui::EndChild(); } };
            if (show && open) draw_regions(registry_, *window, context, requests);
        }
    }
    requests.execute_pending();
}

void Workspace::draw() {
    auto& interaction = registry_.interaction();
    EditorRegistry::DispatchScope guard(registry_.dispatch_depth_);
    const auto context = registry_.context();
    interaction.run_guarded([&] {
        const auto id = draw_main_menu(registry_, context);
        if (!id.empty()) registry_.invoke(id, context);
    });
    interaction.run_guarded([&] { draw_toolbar(registry_, context); });
    const bool compact = ImGui::GetMainViewport()->WorkSize.x < ImGui::GetFontSize() * 52;
    dock_windows(compact);
    if (compact) interaction.run_guarded([&] { draw_compact(); });
    else {
        for (const auto* window: registry_.windows()) {
            interaction.run_guarded([&] { draw_window(window->id_); });
        }
    }
    draw_status_bar(context);
}

} // namespace editor
