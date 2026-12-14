#pragma once

#include "vulcal_editor/core/editor_context.h"
#include "vulcal_editor/core/editor_frame.h"
#include "vulcal_editor/operators/operator_invocation.h"
#include "vulcal_editor/ui/property_ui.h"
#include "vulcal_editor/workspace/workspace.h"
#include "vulcal_editor/settings/preferences.h"

#include <cstdint>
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
    template<typename... Params>
    void add_operator(OperatorDefinition<Params...> op) {
        operators_.push_back(std::make_unique<detail::RegisteredOperator<Params...>>(std::move(op)));
    }
    // Plugin-local reflection descriptors never enter the scene schema.
    vulcal::reflect::Registry& types() { return types_; }
    vulcal::reflect::Registry& parameter_types() { return types(); }
    template<typename T>
    void workspace_state(T& state, unsigned version = 1) {
        if (state_) throw std::invalid_argument("Only one workspace state per plugin");
        state_ = StateBinding::bind(state, version);
    }
    template<typename T>
    void preferences(T& value, PreferenceOptions options,
                     std::type_identity_t<std::function<void(const T&)>> validate = {}) {
        if (preferences_) throw std::invalid_argument("Only one preference section per plugin");
        preferences_ = PreferenceBinding::bind<T>(value, std::move(options), std::move(validate));
    }
    void menu(std::string menu, std::string id, bool separator_before = false);
    void popup(std::string popup, std::string id, bool separator_before = false);
    void bind(ImGuiKeyChord chord, std::string id);
    void frame_hooks(FrameHooks hooks) { hooks_.push_back(std::move(hooks)); }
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
    friend class Workspace;
    std::optional<StateBinding> state_;
    std::optional<PreferenceBinding> preferences_;
    struct Field {
        std::type_index type_;
        std::string name_;
        PropertyDrawer draw_;
    };
    std::vector<FrameHooks> hooks_;
    std::vector<WindowDefinition> windows_;
    std::vector<PanelDefinition> panels_;
    std::vector<ToolbarEntry> toolbar_;
    std::vector<Field> fields_;
    std::vector<std::pair<std::type_index, ObjectDrawer>> objects_;
    vulcal::reflect::Registry types_;
    std::vector<std::unique_ptr<OperatorInfo>> operators_;
    std::vector<MenuEntry> menus_;
    std::vector<KeyBinding> bindings_;
};

class EditorRegistry {
public:
    explicit EditorRegistry(EditorSession& session) : session_(session) {}
    EditorRegistry(const EditorRegistry&) = delete;
    EditorRegistry& operator=(const EditorRegistry&) = delete;
    ~EditorRegistry();

    // The returned reference is borrowed until removal or clear().
    template<typename Plugin, typename... Args>
    Plugin& add_plugin(Args&&... args) {
        require_idle();
        const std::string id(Plugin::id);
        if (id.empty() || has_plugin(id)) throw std::invalid_argument("Invalid or duplicate editor plugin: " + id);
        auto instance = std::make_shared<Plugin>(std::forward<Args>(args)...);
        PluginRegistration registration;
        {
            DispatchScope scope(dispatch_depth_);
            instance->register_editor(registration);
        }
        install(id, instance, std::move(registration));
        return *instance;
    }

    bool has_plugin(std::string_view id) const;
    bool remove_plugin(std::string_view id);
    void clear();

    void begin_frame();
    void draw_menu_bar_items(float right_edge) const;
    bool update_input(float seconds, SDL_Window* window);
    void render(EditorRenderFrame& frame);
    void after_render(vulchovy::render::Renderer& renderer);

    Preferences& preferences() { return preferences_; }
    const Preferences& preferences() const { return preferences_; }
    Workspace& workspace() const { return workspace_; }
    const WindowDefinition* find_window(std::string_view id) const;
    std::span<const WindowDefinition* const> windows() const { return windows_; }
    std::span<const PanelDefinition* const> panels() const { return panels_; }
    std::span<const ToolbarEntry> toolbar() const { return toolbar_; }

    EditorInteraction& interaction() const { return interaction_; }
    EditorContext context(std::optional<vulcal::scene::Entity> target = {}) const;
    // All published views are borrowed until the next successful registration change.
    std::uint64_t revision() const { return revision_; }
    std::span<const OperatorInfo* const> operators() const { return operator_list_; }
    const OperatorInfo* find(std::string_view id) const;
    std::string label(std::string_view id, const EditorContext& context) const;
    bool poll(std::string_view id, const EditorContext& context) const;
    bool checked(std::string_view id, const EditorContext& context) const;
    OperatorResult execute(std::string_view id, const EditorContext& context) const;
    template<typename Params>
    OperatorResult execute(std::string_view id, const EditorContext& ctx, Params params) const {
        DispatchScope scope(dispatch_depth_);
        const auto& op = typed<Params>(id);
        if (&ctx.session() != &session_) return OperatorResult::Disabled;
        return run(op, context(ctx.target_), *op.with_params(std::move(params)));
    }
    OperatorResult invoke(std::string_view id, const EditorContext& context) const;
    // Explicit presets replace interactive initialization but still show the dialog.
    template<typename Params>
    OperatorResult invoke(std::string_view id, const EditorContext& ctx, Params params) const {
        DispatchScope scope(dispatch_depth_);
        const auto& op = typed<Params>(id);
        if (&ctx.session() != &session_) return OperatorResult::Disabled;
        return start(op, context(ctx.target_), op.with_params(std::move(params)), false);
    }
    std::string_view pending_operator() const;
    OperatorResult confirm_operator() const;
    void cancel_operator() const;
    void draw_dialogs();
    ImGuiKeyChord shortcut(std::string_view id) const;
    std::span<const std::string> main_menus() const { return main_menus_; }
    std::span<const MenuEntry> menus() const { return menus_; }
    std::span<const KeyBinding> keymap() const { return bindings_; }

private:
    friend class UILayout;
    friend class Workspace;
    friend class EditorLayer;
    friend class Preferences;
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
    struct Pending {
        std::string id_;
        std::uint64_t generation_;
        std::optional<base::UUID> target_;
        std::unique_ptr<OperatorInvocation> call_;
        std::string error_;
    };
    template<typename Params>
    const detail::RegisteredOperator<Params>& typed(std::string_view id) const {
        const auto* op = dynamic_cast<const detail::RegisteredOperator<Params>*>(find(id));
        if (!op) throw std::invalid_argument("Unknown operator or parameter type mismatch: " + std::string(id));
        return *op;
    }
    struct Binding {
        const OperatorInfo* op_;
        const vulcal::reflect::Registry* types_;
    };
    void draw_operator_dialog();
    bool draw_dialog_contents(const OperatorInfo& op, const EditorContext& ctx, UIActions& actions, float width);
    OperatorResult start(const OperatorInfo& op, const EditorContext& ctx, std::unique_ptr<OperatorInvocation> call,
                         bool prepare) const;
    std::optional<EditorContext> resolve(const Pending& pending) const;
    OperatorResult run(const OperatorInfo& op, const EditorContext& context, const OperatorInvocation& call) const;
    void install(std::string id, std::shared_ptr<void> instance, PluginRegistration registration);
    void rebuild_bindings(const PluginEntry* exclude = nullptr);
    void require_idle() const;

    EditorSession& session_;
    mutable Workspace workspace_{ *this };
    Preferences preferences_{ *this };
    std::vector<const FrameHooks*> hooks_;
    std::vector<const WindowDefinition*> windows_;
    std::vector<const PanelDefinition*> panels_;
    std::vector<ToolbarEntry> toolbar_;
    std::vector<std::unique_ptr<PluginEntry>> plugins_;
    std::unordered_map<std::type_index, Drawers> drawers_;
    std::uint64_t revision_ = 0;
    std::vector<const OperatorInfo*> operator_list_;
    std::unordered_map<std::string_view, Binding> operators_;
    mutable EditorInteraction interaction_;
    mutable std::optional<Pending> pending_;
    std::string open_dialog_;
    std::string error_message_;
    std::vector<std::string> main_menus_;
    std::vector<MenuEntry> menus_;
    std::vector<KeyBinding> bindings_;
    mutable unsigned dispatch_depth_ = 0;
};

} // namespace editor
