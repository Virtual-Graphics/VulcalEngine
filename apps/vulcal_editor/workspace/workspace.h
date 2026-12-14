#pragma once

#include "vulcal_editor/operators/operator.h"
#include "vulcal_editor/settings/settings_storage.h"
#include "vulcal_editor/workspace/workspace_storage.h"

#include <cstdint>
#include <optional>
#include <string_view>

namespace editor {

class EditorRegistry;
class UILayout;
class PluginRegistration;

enum class DockArea { Left, Center, Right, Bottom, Floating };
enum class Region { Header, Content, Footer };
enum class ToolbarGroup { Left, Center, Right };
enum class ToolbarStyle { Icon, Label, Positive, Destructive };

using PanelDraw = std::function<void(UILayout&, const EditorContext&)>;

struct WindowDefinition {
    std::string id_;
    std::string title_;
    DockArea dock_ = DockArea::Floating;
    std::string icon_;
    bool default_open_ = true;
    // A canvas owns the remaining area, with no window padding or scrolling.
    bool canvas_ = false;
    bool read_only_on_play_ = false;
    std::string legacy_name_;
    // Handle empty-space input only after all extension widgets have been submitted.
    PanelDraw background_;

    std::string name() const;
};

struct PanelDefinition {
    std::string id_;
    std::string window_;
    Region region_ = Region::Content;
    PanelDraw draw_;
    // An empty title draws inline instead of creating a collapsible section.
    std::string title_;
    Operator::Predicate poll_;
    bool default_open_ = true;
};

struct ToolbarEntry {
    std::string operator_id_;
    ToolbarGroup group_;
    ToolbarStyle style_;
};

enum class WorkspaceAction { New, Duplicate, Rename, Switch, Save, Reset, Delete };

struct WorkspacePreferences {
    bool auto_save_ = true;
    float delay_ = 2;
};

struct WorkspaceRequest {
    WorkspaceAction action_;
    std::string id_;
    std::string name_;
};

// Per editor instance. Only stable IDs and preferences survive plugin removal.
class Workspace {
public:
    explicit Workspace(EditorRegistry& registry) : registry_(registry) {}
    Workspace(const Workspace&) = delete;
    Workspace& operator=(const Workspace&) = delete;

    bool is_open(std::string_view id) const;
    void set_open(std::string_view id, bool open);
    void reset_layout();
    const WorkspaceCatalog& catalog() const { return catalog_; }
    const WorkspaceEntry& active() const { return *catalog_.find(catalog_.active_); }
    void initialize(const std::filesystem::path& root, const std::filesystem::path& legacy = {});
    void mark_dirty() { save_.mark_dirty(); }
    bool dirty() const { return save_.dirty(); }
    bool busy() const { return request_.has_value(); }
    void request(WorkspaceRequest request);
    // Called between ImGui frames, not during window or operator callbacks.
    void update(float seconds);
    void flush();
    void draw();
    void draw_window(std::string_view id);

private:
    friend class EditorRegistry;
    void restore_plugin(const std::string& id, const PluginRegistration& registration);
    void capture_plugin(const std::string& id, const PluginRegistration& registration);
    WorkspaceSnapshot capture() const;
    void restore(WorkspaceSnapshot snapshot);
    void apply(const WorkspaceRequest& request);
    void change_project(std::string project);
    void dock_windows(bool compact);
    void draw_compact();
    EditorRegistry& registry_;
    WorkspaceCatalog catalog_;
    WorkspaceSnapshot current_;
    std::optional<WorkspaceStorage> storage_;
    std::map<std::string, WorkspaceSnapshot> memory_;
    std::string project_;
    std::optional<std::uint64_t> generation_;
    std::optional<std::uint64_t> dock_revision_;
    std::optional<WorkspaceRequest> request_;
    settings::AutoSave save_;
    bool catalog_dirty_ = false;
    bool error_reported_ = false;
    bool reset_ = false;
};

} // namespace editor
