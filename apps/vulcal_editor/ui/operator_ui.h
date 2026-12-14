#pragma once

#include "vulcal_editor/core/editor_context.h"
#include "vulcal_editor/operators/operator.h"

#include <optional>
#include <string>
#include <string_view>

namespace editor {
class EditorRegistry;
struct OperatorInfo;

struct OperatorState {
    bool enabled_;
    bool checked_;
    std::string label_;
    std::string failure_;
};

OperatorState operator_state(const EditorRegistry& registry, const EditorContext& context, const OperatorInfo& op);

// One draw pass, one explicit target. Do not run structural actions inside a draft edit.
class UIActions {
public:
    UIActions(const EditorRegistry& registry, EditorContext context) : registry_(registry), context_(context) {}
    const EditorRegistry& registry() const { return registry_; }
    bool button(std::string_view id, bool icon_only = false, OperatorPreset preset = {});
    void defer(std::string_view id, vulcal::scene::Entity target);
    bool has_pending() const { return !pending_.empty(); }
    void execute_pending();

private:
    const EditorRegistry& registry_;
    EditorContext context_;
    std::string pending_;
    OperatorPreset preset_;
    std::optional<vulcal::scene::Entity> target_;
};

// The caller dispatches after leaving the menu or entity traversal. Returned IDs
// borrow the registry and are only valid until the next registration change.
std::string_view draw_main_menu(const EditorRegistry& registry, const EditorContext& context);
std::string_view draw_operator_menu(const EditorRegistry& registry, const EditorContext& context,
                                    std::string_view name, bool popup);
std::string_view pressed_shortcut(const EditorRegistry& registry, bool camera_captured);

} // namespace editor
