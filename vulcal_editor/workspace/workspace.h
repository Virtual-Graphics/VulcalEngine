#pragma once

#include "vulcal_editor/operators/operator.h"

#include <map>
#include <string_view>

namespace editor {

class EditorActions;
class EditorRegistry;
class UILayout;

enum class DockArea { Left, Center, Right, Floating };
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

// Per editor instance. Only stable IDs and preferences survive plugin removal.
class Workspace {
public:
    explicit Workspace(EditorRegistry& registry) : registry_(registry) {}
    Workspace(const Workspace&) = delete;
    Workspace& operator=(const Workspace&) = delete;

    bool is_open(std::string_view id) const;
    void set_open(std::string_view id, bool open);
    void reset_layout();
    void install_settings();
    void draw(EditorActions& actions);
    void draw_window(std::string_view id);

private:
    void dock_windows(bool compact);
    void draw_compact();
    EditorRegistry& registry_;
    std::map<std::string, bool, std::less<>> visibility_;
    bool reset_ = false;
};

} // namespace editor
