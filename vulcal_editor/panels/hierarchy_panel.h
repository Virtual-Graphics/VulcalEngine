#pragma once

namespace editor {

class EditorSession;
class EditorRegistry;

class HierarchyPanel {
public:
    void draw(EditorSession& session, const EditorRegistry& registry, bool& open) const;
};

} // namespace editor
