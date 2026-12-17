#pragma once

#include "reflection/registry.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <typeindex>
#include <unordered_map>
#include <utility>

namespace editor {

class EditorActions;
class PropertyEditor;

// Bound to a single draw call. File dialogs must run after committing the draft.
struct InspectorActions {
    bool can_import_ = false;
    void (EditorActions::*pending_)() = nullptr;
    std::function<void(EditorActions&)> pending_action_;
};

struct InspectorField {
    const vulcal::reflect::Registry& types_;
    const vulcal::reflect::PropertyInfo& property_;
    vulcal::reflect::ValueRef value_;
    std::string label_;
    std::optional<vulcal::reflect::Range> range_;
    InspectorActions& actions_;

    bool draw_default() const;
    float step(float fallback = 0.01f) const;
};

struct InspectorGroup {
    const PropertyEditor& editor_;
    const vulcal::reflect::Registry& types_;
    const vulcal::reflect::TypeInfo& type_;
    vulcal::reflect::ValueRef object_;
    InspectorActions& actions_;

    bool draw_all() const;
    bool draw(std::string_view name, std::optional<vulcal::reflect::Range> range = {}) const;
};

// Overrides belong to an editor, not to the runtime reflection registry. A
// drawer returns true only when it changed the supplied field or component.
class PropertyEditor {
public:
    using FieldDrawer = std::function<bool(const InspectorField&)>;
    using ComponentDrawer = std::function<bool(const InspectorGroup&)>;

    template<typename T>
    void field(std::string name, FieldDrawer drawer) {
        overrides_[typeid(T)].fields_.insert_or_assign(std::move(name), std::move(drawer));
    }

    template<typename T>
    void component(ComponentDrawer drawer) {
        overrides_[typeid(T)].component_ = std::move(drawer);
    }

    bool draw(const vulcal::reflect::Registry& types, vulcal::reflect::ValueRef object, InspectorActions& actions) const;

private:
    friend struct InspectorGroup;
    bool draw_field(const InspectorGroup& group, const vulcal::reflect::PropertyInfo& property,
                    std::optional<vulcal::reflect::Range> range) const;

    struct Overrides {
        ComponentDrawer component_;
        std::unordered_map<std::string, FieldDrawer> fields_;
    };
    std::unordered_map<std::type_index, Overrides> overrides_;
};

void register_builtin_drawers(PropertyEditor& editor);
std::string inspector_label(std::string_view name, const vulcal::reflect::Attributes& attributes);

} // namespace editor
