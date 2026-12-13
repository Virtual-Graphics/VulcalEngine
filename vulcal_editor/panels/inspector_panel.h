#pragma once

#include "vulcal_editor/inspector/property_editor.h"

namespace editor {

class EditorRegistry;
class EditorSession;

class InspectorPanel {
public:
    InspectorPanel();
    PropertyEditor& properties() { return properties_; }
    void draw(EditorSession& context, const EditorRegistry& registry, bool& open) const;

private:
    PropertyEditor properties_;
};

} // namespace editor
