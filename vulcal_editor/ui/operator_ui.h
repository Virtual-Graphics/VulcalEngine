#pragma once

#include <string_view>

namespace editor {
class EditorRegistry;
class EditorContext;

// The caller dispatches after leaving the menu or entity traversal. Returned IDs
// borrow the registry and are only valid until the next registration change.
std::string_view draw_main_menu(const EditorRegistry& registry, const EditorContext& context);
std::string_view draw_operator_menu(const EditorRegistry& registry, const EditorContext& context,
                                    std::string_view name, bool popup);
std::string_view pressed_shortcut(const EditorRegistry& registry, bool camera_captured);

} // namespace editor
