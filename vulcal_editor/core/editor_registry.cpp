#include "vulcal_editor/core/editor_registry.h"

#include <algorithm>
#include <unordered_set>

namespace editor {

void PluginRegistration::menu(std::string menu, std::string id, bool separator_before) {
    menus_.push_back({ std::move(menu), std::move(id), separator_before, false });
}

void PluginRegistration::popup(std::string popup, std::string id, bool separator_before) {
    menus_.push_back({ std::move(popup), std::move(id), separator_before, true });
}

void PluginRegistration::bind(ImGuiKeyChord chord, std::string id) {
    bindings_.push_back({ chord, std::move(id) });
}

EditorRegistry::~EditorRegistry() { clear(); }

void EditorRegistry::require_idle() const {
    if (dispatch_depth_) throw std::logic_error("Cannot change plugins while dispatching an operator");
}

bool EditorRegistry::has_plugin(std::string_view id) const {
    return std::ranges::any_of(plugins_, [&](const auto& entry) { return entry->id_ == id; });
}

void EditorRegistry::install(std::string id, std::shared_ptr<void> instance, PluginRegistration registration) {
    require_idle();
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
    // Refuse to orphan another plugin's menu or key binding.
    rebuild_bindings(it->get());
    plugins_.erase(it);
    return true;
}

void EditorRegistry::clear() {
    require_idle();
    main_menus_.clear();
    menus_.clear();
    bindings_.clear();
    while (!plugins_.empty()) plugins_.pop_back();
}

void EditorRegistry::rebuild_bindings(const PluginEntry* exclude) {
    std::unordered_set<std::string_view> ids;
    std::unordered_set<ImGuiKeyChord> chords;
    std::vector<std::string> main_menus;
    std::vector<MenuEntry> menus;
    std::vector<KeyBinding> bindings;
    for (const auto& plugin: plugins_) {
        if (plugin.get() == exclude) continue;
        const auto& registration = plugin->registration_;
        for (const auto& op: registration.operators_) {
            if (op.id_.empty() || op.label_.empty() || !op.execute_ || !ids.insert(op.id_).second)
                throw std::invalid_argument("Invalid or duplicate editor operator: " + op.id_);
        }
        for (const auto& menu: registration.menus_) {
            if (menu.menu_.empty() || !ids.contains(menu.operator_id_))
                throw std::invalid_argument("Invalid menu or missing operator: " + menu.operator_id_);
            if (!menu.popup_ && std::ranges::find(main_menus, menu.menu_) == main_menus.end()) main_menus.push_back(menu.menu_);
            menus.push_back(menu);
        }
        for (const auto& binding: registration.bindings_) {
            const auto key = binding.chord_ & ~ImGuiMod_Mask_;
            if (key < ImGuiKey_NamedKey_BEGIN || key >= ImGuiKey_NamedKey_END || !chords.insert(binding.chord_).second ||
                !ids.contains(binding.operator_id_))
                throw std::invalid_argument("Invalid or conflicting shortcut for operator: " + binding.operator_id_);
            bindings.push_back(binding);
        }
    }
    main_menus_.swap(main_menus);
    menus_.swap(menus);
    bindings_.swap(bindings);
}

const Operator* EditorRegistry::find(std::string_view id) const {
    for (const auto& plugin: plugins_) {
        const auto& ops = plugin->registration_.operators_;
        auto it = std::ranges::find(ops, id, &Operator::id_);
        if (it != ops.end()) return &*it;
    }
    return nullptr;
}

ImGuiKeyChord EditorRegistry::shortcut(std::string_view id) const {
    auto it = std::ranges::find(bindings_, id, &KeyBinding::operator_id_);
    return it == bindings_.end() ? ImGuiKey_None : it->chord_;
}

bool EditorRegistry::poll(std::string_view id, const EditorContext& context) const {
    DispatchScope scope(dispatch_depth_);
    const auto* op = find(id);
    return op && (!op->poll_ || op->poll_(context));
}

bool EditorRegistry::checked(std::string_view id, const EditorContext& context) const {
    DispatchScope scope(dispatch_depth_);
    const auto* op = find(id);
    return op && op->checked_ && op->checked_(context);
}

OperatorResult EditorRegistry::execute(std::string_view id, const EditorContext& context) const {
    DispatchScope scope(dispatch_depth_);
    const auto* op = find(id);
    if (!op) throw std::invalid_argument("Unknown editor operator: " + std::string(id));
    if (op->poll_ && !op->poll_(context)) return OperatorResult::Disabled;
    return op->execute_(context);
}

} // namespace editor
