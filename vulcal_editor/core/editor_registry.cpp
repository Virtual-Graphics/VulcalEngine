#include "vulcal_editor/core/editor_registry.h"
#include "vulcal_editor/core/editor_context.h"
#include "vulcal_editor/ui/ui_layout.h"
#include "base/logger.h"

#include <algorithm>
#include <unordered_set>

namespace editor {
namespace {

bool enabled(const Operator& op, const EditorContext& context) {
    if (op.transaction_ == TransactionPolicy::Scene &&
        (!context.session().has_scene() || context.session().playing() || context.document().history_faulted())) return false;
    return !op.poll_ || op.poll_(context);
}

bool valid_workspace_id(std::string_view id) {
    constexpr auto allowed = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-";
    return !id.empty() && id.find_first_not_of(allowed) == std::string_view::npos;
}

} // namespace

void PluginRegistration::menu(std::string menu, std::string id, bool separator_before) {
    menus_.push_back({ std::move(menu), std::move(id), separator_before, false });
}

void PluginRegistration::popup(std::string popup, std::string id, bool separator_before) {
    menus_.push_back({ std::move(popup), std::move(id), separator_before, true });
}

void PluginRegistration::bind(ImGuiKeyChord chord, std::string id) {
    bindings_.push_back({ chord, std::move(id) });
}

EditorRegistry::~EditorRegistry() {
    try {
        clear();
    } catch (...) {
        base::log::error("[editor] Failed to resolve an interaction during plugin teardown");
        while (!plugins_.empty()) plugins_.pop_back();
    }
}

void EditorRegistry::require_idle() const {
    if (dispatch_depth_) throw std::logic_error("Cannot change plugins during editor callbacks");
}

bool EditorRegistry::has_plugin(std::string_view id) const {
    return std::ranges::any_of(plugins_, [&](const auto& entry) { return entry->id_ == id; });
}

void EditorRegistry::install(std::string id, std::shared_ptr<void> instance, PluginRegistration registration) {
    require_idle();
    for (const auto& window: registration.windows_) {
        const auto toggle = "view." + window.id_;
        registration.add_operator({ .id_ = toggle, .label_ = window.title_,
            .execute_ = [this, key = window.id_](const EditorContext&) {
                workspace_.set_open(key, !workspace_.is_open(key));
                return OperatorResult::Finished;
            },
            .checked_ = [this, key = window.id_](const EditorContext&) { return workspace_.is_open(key); },
            .icon_ = window.icon_ });
        registration.menu("View", toggle);
    }
    auto entry = std::make_unique<PluginEntry>(PluginEntry{ std::move(id), std::move(instance), std::move(registration) });
    plugins_.push_back(std::move(entry));
    try {
        rebuild_bindings();
    } catch (...) {
        plugins_.pop_back();
        throw;
    }
}

bool EditorRegistry::remove_plugin(std::string_view id) {
    require_idle();
    auto it = std::ranges::find_if(plugins_, [&](const auto& entry) { return entry->id_ == id; });
    if (it == plugins_.end()) return false;
    // Refuse to orphan another plugin's panel, menu, toolbar or key binding.
    rebuild_bindings(it->get());
    plugins_.erase(it);
    return true;
}

void EditorRegistry::clear() {
    require_idle();
    DispatchScope scope(dispatch_depth_);
    for (const auto& plugin: plugins_) session_.document().release_interaction(plugin->id_);
    windows_.clear();
    panels_.clear();
    toolbar_.clear();
    drawers_.clear();
    operators_.clear();
    main_menus_.clear();
    menus_.clear();
    bindings_.clear();
    while (!plugins_.empty()) plugins_.pop_back();
}

void EditorRegistry::rebuild_bindings(const PluginEntry* exclude) {
    decltype(windows_) windows;
    decltype(panels_) panels;
    decltype(toolbar_) toolbar;
    std::unordered_set<std::string_view> panel_ids, toolbar_ids, canvas_contents;
    decltype(drawers_) drawers;
    decltype(operators_) operators;
    std::unordered_set<ImGuiKeyChord> chords;
    std::vector<std::string> main_menus;
    std::vector<MenuEntry> menus;
    std::vector<KeyBinding> bindings;
    for (const auto& plugin: plugins_) {
        if (plugin.get() == exclude) continue;
        const auto& registration = plugin->registration_;
        for (const auto& window: registration.windows_) {
            if (!valid_workspace_id(window.id_) || window.title_.empty() ||
                std::ranges::find(windows, window.id_, &WindowDefinition::id_) != windows.end())
                throw std::invalid_argument("Invalid or duplicate editor window: " + window.id_);
            windows.push_back(&window);
        }
        for (const auto& panel: registration.panels_) {
            const auto target = std::ranges::find(windows, panel.window_, &WindowDefinition::id_);
            if (!valid_workspace_id(panel.id_) || !panel.draw_ || !panel_ids.insert(panel.id_).second || target == windows.end())
                throw std::invalid_argument("Invalid panel or missing editor window: " + panel.id_);
            if ((*target)->canvas_ && (panel.region_ == Region::Footer ||
                (panel.region_ == Region::Content && !canvas_contents.insert(panel.window_).second)))
                throw std::invalid_argument("A canvas supports headers and a single content panel: " + panel.id_);
            panels.push_back(&panel);
        }
        for (const auto& [type, drawer]: registration.objects_) {
            auto& slot = drawers[type].object_;
            if (!drawer || slot.callback_) throw std::invalid_argument("Invalid or duplicate object drawer in " + plugin->id_);
            slot = { &drawer, plugin->id_ };
        }
        for (const auto& field: registration.fields_) {
            const OwnedDrawer<PropertyDrawer> drawer{ &field.draw_, plugin->id_ };
            if (!field.draw_ || field.name_.empty() || !drawers[field.type_].fields_.emplace(field.name_, drawer).second)
                throw std::invalid_argument("Invalid or duplicate property drawer: " + field.name_);
        }
        for (const auto& op: registration.operators_) {
            if (op.id_.empty() || op.label_.empty() || !op.execute_ || !operators.emplace(op.id_, &op).second)
                throw std::invalid_argument("Invalid or duplicate editor operator: " + op.id_);
        }
        for (const auto& item: registration.toolbar_) {
            if (!operators.contains(item.operator_id_) || !toolbar_ids.insert(item.operator_id_).second)
                throw std::invalid_argument("Duplicate toolbar item or missing operator: " + item.operator_id_);
            toolbar.push_back(item);
        }
        for (const auto& menu: registration.menus_) {
            if (menu.menu_.empty() || !operators.contains(menu.operator_id_))
                throw std::invalid_argument("Invalid menu or missing operator: " + menu.operator_id_);
            const auto duplicate = std::ranges::any_of(menus, [&](const MenuEntry& item) {
                return item.menu_ == menu.menu_ && item.popup_ == menu.popup_ && item.operator_id_ == menu.operator_id_;
            });
            if (duplicate) throw std::invalid_argument("Duplicate menu item: " + menu.operator_id_);
            if (!menu.popup_ && std::ranges::find(main_menus, menu.menu_) == main_menus.end()) main_menus.push_back(menu.menu_);
            menus.push_back(menu);
        }
        for (const auto& binding: registration.bindings_) {
            const auto key = binding.chord_ & ~ImGuiMod_Mask_;
            if (key < ImGuiKey_NamedKey_BEGIN || key >= ImGuiKey_NamedKey_END || !chords.insert(binding.chord_).second ||
                !operators.contains(binding.operator_id_))
                throw std::invalid_argument("Invalid or conflicting shortcut for operator: " + binding.operator_id_);
            bindings.push_back(binding);
        }
    }
    // Validate every dependent binding first. A rejected removal must not
    // commit a drag, and a failed cancellation must not publish new bindings.
    if (exclude) {
        DispatchScope scope(dispatch_depth_);
        session_.document().release_interaction(exclude->id_);
    }
    windows_.swap(windows);
    panels_.swap(panels);
    toolbar_.swap(toolbar);
    drawers_.swap(drawers);
    operators_.swap(operators);
    main_menus_.swap(main_menus);
    menus_.swap(menus);
    bindings_.swap(bindings);
}

bool EditorRegistry::draw_object(UILayout& ui, vulcal::reflect::ValueRef object) const {
    const auto it = drawers_.find(object.type());
    if (it == drawers_.end() || !it->second.object_.callback_) return false;
    DispatchScope scope(dispatch_depth_);
    const auto& drawer = it->second.object_;
    (*drawer.callback_)(ui, object);
    if (ui.changed()) ui.edit_.contributors_.push_back(drawer.owner_);
    return true;
}

bool EditorRegistry::draw_property(std::type_index type, const PropertyField& field) const {
    if (const auto it = drawers_.find(type); it != drawers_.end()) {
        const auto& fields = it->second.fields_;
        if (const auto found = fields.find(field.property_.name()); found != fields.end()) {
            DispatchScope scope(dispatch_depth_);
            const auto& drawer = found->second;
            const bool changed = (*drawer.callback_)(field);
            if (changed) field.ui_.edit_.contributors_.push_back(drawer.owner_);
            return changed;
        }
    }
    return field.draw_default();
}

const WindowDefinition* EditorRegistry::find_window(std::string_view id) const {
    const auto it = std::ranges::find(windows_, id, &WindowDefinition::id_);
    return it != windows_.end() ? *it : nullptr;
}

const Operator* EditorRegistry::find(std::string_view id) const {
    auto it = operators_.find(id);
    return it == operators_.end() ? nullptr : it->second;
}

ImGuiKeyChord EditorRegistry::shortcut(std::string_view id) const {
    auto it = std::ranges::find(bindings_, id, &KeyBinding::operator_id_);
    return it == bindings_.end() ? ImGuiKey_None : it->chord_;
}

std::string EditorRegistry::label(std::string_view id, const EditorContext& context) const {
    DispatchScope scope(dispatch_depth_);
    const auto* op = find(id);
    if (!op) return {};
    if (op->context_label_ && &context.session() == &session_) return op->context_label_(context);
    return op->label_;
}

bool EditorRegistry::poll(std::string_view id, const EditorContext& context) const {
    DispatchScope scope(dispatch_depth_);
    const auto* op = find(id);
    return &context.session() == &session_ && op && enabled(*op, context);
}

bool EditorRegistry::checked(std::string_view id, const EditorContext& context) const {
    DispatchScope scope(dispatch_depth_);
    const auto* op = find(id);
    return &context.session() == &session_ && op && op->checked_ && op->checked_(context);
}

OperatorResult EditorRegistry::execute(std::string_view id, const EditorContext& context) const {
    DispatchScope scope(dispatch_depth_);
    const auto* op = find(id);
    if (!op) throw std::invalid_argument("Unknown editor operator: " + std::string(id));
    if (&context.session() != &session_ || !enabled(*op, context)) return OperatorResult::Disabled;
    if (op->transaction_ == TransactionPolicy::None) return op->execute_(context);

    // Record data, not this callback: redo works even after plugin removal.
    OperatorResult result = OperatorResult::Cancelled;
    context.document().transaction(op->label_, [&] {
        result = op->execute_(context);
        return result == OperatorResult::Finished ? EditDecision::Commit : EditDecision::Cancel;
    });
    return result;
}

} // namespace editor
