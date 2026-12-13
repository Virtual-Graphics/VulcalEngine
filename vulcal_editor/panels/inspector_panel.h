#pragma once

#include "vulcal_editor/inspector/property_editor.h"

namespace editor {

class EditorActions;
class EditorContext;

class InspectorPanel {
public:
    InspectorPanel();
    PropertyEditor& properties() { return properties_; }
    void draw(EditorContext& context, bool& open, EditorActions* actions = nullptr) const;

private:
    PropertyEditor properties_;
};

} // namespace editor
