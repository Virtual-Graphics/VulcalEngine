#pragma once

#include "vulcal_editor/operators/operator.h"
#include "vulcal_editor/ui/property_ui.h"
#include "vulcal_editor/workspace/workspace.h"

#include <imgui.h>
#include <memory>
#include <span>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace editor {

class EditorSession;

struct MenuEntry {
    std::string menu_;
    std::string operator_id_;
    bool separator_before_ = false;
    bool popup_ = false;
};

struct KeyBinding {
    ImGuiKeyChord chord_;
    std::string operator_id_;
};

// Temporary builder. The registry validates all contributions before publishing any of them.
class PluginRegistration {
public:
    void add_operator(Operator op) { operators_.push_back(std::move(op)); }
    void menu(std::string menu, std::string id, bool separator_before = false);
    void popup(std::string popup, std::string id, bool separator_before = false);
    void bind(ImGuiKeyChord chord, std::string id);
    void window(WindowDefinition window) { windows_.push_back(std::move(window)); }
    void panel(PanelDefinition panel) { panels_.push_back(std::move(panel)); }
    void toolbar(std::string id, ToolbarGroup group = ToolbarGroup::Left, ToolbarStyle style = ToolbarStyle::Icon) {
        toolbar_.push_back({ std::move(id), group, style });
    }

    template<typename T>
    void property_drawer(std::string name, PropertyDrawer drawer) {
        fields_.push_back({ typeid(T), std::move(name), std::move(drawer) });
    }

    template<typename T>
    void object_drawer(ObjectDrawer drawer) {
        objects_.emplace_back(typeid(T), std::move(drawer));
    }

private:
    friend class EditorRegistry;
    struct Field {
        std::type_index type_;
        std::string name_;
        PropertyDrawer draw_;
    };
    std::vector<WindowDefinition> windows_;
    std::vector<PanelDefinition> panels_;
    std::vector<ToolbarEntry> toolbar_;
    std::vector<Field> fields_;
    std::vector<std::pair<std::type_index, ObjectDrawer>> objects_;
    std::vector<Operator> operators_;
    std::vector<MenuEntry> menus_;
    std::vector<KeyBinding> bindings_;
};

class EditorRegistry {
public:
    explicit EditorRegistry(EditorSession& session) : session_(session) {}
    EditorRegistry(const EditorRegistry&) = delete;
    EditorRegistry& operator=(const EditorRegistry&) = delete;
    ~EditorRegistry();

    template<typename Plugin, typename... Args>
    void add_plugin(Args&&... args) {
        require_idle();
        const std::string id(Plugin::id);
        if (id.empty() || has_plugin(id)) throw std::invalid_argument("Invalid or duplicate editor plugin: " + id);
        auto instance = std::make_shared<Plugin>(std::forward<Args>(args)...);
        PluginRegistration registration;
        {
            DispatchScope scope(dispatch_depth_);
            instance->register_editor(registration);
        }
        install(id, std::move(instance), std::move(registration));
    }

    bool has_plugin(std::string_view id) const;
    bool remove_plugin(std::string_view id);
    void clear();

    Workspace& workspace() { return workspace_; }
    const WindowDefinition* find_window(std::string_view id) const;
    std::span<const WindowDefinition* const> windows() const { return windows_; }
    std::span<const PanelDefinition* const> panels() const { return panels_; }
    std::span<const ToolbarEntry> toolbar() const { return toolbar_; }

    const Operator* find(std::string_view id) const;
    std::string label(std::string_view id, const EditorContext& context) const;
    bool poll(std::string_view id, const EditorContext& context) const;
    bool checked(std::string_view id, const EditorContext& context) const;
    OperatorResult execute(std::string_view id, const EditorContext& context) const;
    ImGuiKeyChord shortcut(std::string_view id) const;
    std::span<const std::string> main_menus() const { return main_menus_; }
    std::span<const MenuEntry> menus() const { return menus_; }
    std::span<const KeyBinding> keymap() const { return bindings_; }

private:
    friend class UILayout;
    friend class Workspace;
    bool draw_object(UILayout& ui, vulcal::reflect::ValueRef object) const;
    bool draw_property(std::type_index type, const PropertyField& field) const;
    template<typename Drawer>
    struct OwnedDrawer {
        const Drawer* callback_ = nullptr;
        std::string_view owner_;
    };
    struct Drawers {
        OwnedDrawer<ObjectDrawer> object_;
        std::unordered_map<std::string_view, OwnedDrawer<PropertyDrawer>> fields_;
    };
    struct DispatchScope {
        explicit DispatchScope(unsigned& depth) : depth_(depth) { ++depth_; }
        ~DispatchScope() { --depth_; }
        unsigned& depth_;
    };
    struct PluginEntry {
        std::string id_;
        // Instance stays at a stable address and outlives callbacks capturing `this`.
        std::shared_ptr<void> instance_;
        PluginRegistration registration_;
    };
    void install(std::string id, std::shared_ptr<void> instance, PluginRegistration registration);
    void rebuild_bindings(const PluginEntry* exclude = nullptr);
    void require_idle() const;

    EditorSession& session_;
    Workspace workspace_{ *this };
    std::vector<const WindowDefinition*> windows_;
    std::vector<const PanelDefinition*> panels_;
    std::vector<ToolbarEntry> toolbar_;
    std::vector<std::unique_ptr<PluginEntry>> plugins_;
    std::unordered_map<std::type_index, Drawers> drawers_;
    std::unordered_map<std::string_view, const Operator*> operators_;
    std::vector<std::string> main_menus_;
    std::vector<MenuEntry> menus_;
    std::vector<KeyBinding> bindings_;
    mutable unsigned dispatch_depth_ = 0;
};

} // namespace editor
