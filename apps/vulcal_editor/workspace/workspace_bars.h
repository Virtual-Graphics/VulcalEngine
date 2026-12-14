#pragma once

namespace editor {

class EditorContext;
class EditorRegistry;

void draw_toolbar(const EditorRegistry& registry, const EditorContext& context);
void draw_status_bar(const EditorContext& context);

} // namespace editor
