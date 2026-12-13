#pragma once

#include "reflection/registry.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace editor {

class UILayout;

// Borrows the current value for one drawer invocation. The layout supplies the label and ID.
struct PropertyField {
    UILayout& ui_;
    const vulcal::reflect::Registry& types_;
    const vulcal::reflect::PropertyInfo& property_;
    vulcal::reflect::ValueRef value_;
    std::string label_;
    std::optional<vulcal::reflect::Range> range_;

    bool draw_default() const;
    float step(float fallback = 0.01f) const;
};

using PropertyDrawer = std::function<bool(const PropertyField&)>;
using ObjectDrawer = std::function<void(UILayout&, vulcal::reflect::ValueRef)>;

std::string property_label(std::string_view name, const vulcal::reflect::Attributes& attributes);

} // namespace editor
