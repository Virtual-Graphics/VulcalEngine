#pragma once

namespace editor {

class EditorRegistry;
class EditorSession;

class InspectorPanel {
public:
    void draw(EditorSession& context, const EditorRegistry& registry, bool& open) const;
};

} // namespace editor
