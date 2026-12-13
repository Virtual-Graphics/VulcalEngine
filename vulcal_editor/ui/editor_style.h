#pragma once

#include <typeindex>

namespace editor::ui {

void apply_editor_style();
bool icon_button(const char* label, float size = 0.0f);
const char* component_icon(std::type_index type);

} // namespace editor::ui
