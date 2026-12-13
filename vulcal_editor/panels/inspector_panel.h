#pragma once

#include "vulcal_editor/inspector/property_editor.h"

namespace editor {

class EditorActions;
class EditorSession;

class InspectorPanel {
public:
    InspectorPanel();
    PropertyEditor& properties() { return properties_; }
    void draw(EditorSession& context, bool& open, EditorActions* actions = nullptr) const;

private:
    PropertyEditor properties_;
};

} // namespace editor
