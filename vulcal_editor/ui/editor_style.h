#pragma once

#include <typeindex>

namespace editor::ui {

void apply_editor_style();
const char* component_icon(std::type_index type);

} // namespace editor::ui
