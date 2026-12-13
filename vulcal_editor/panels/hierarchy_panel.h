#pragma once

namespace editor {

class EditorSession;

class HierarchyPanel {
public:
    void draw(EditorSession& context, bool& open) const;
};

} // namespace editor
