#include "reflection/registry.h"

#include <algorithm>

namespace vulcal::reflect {

const PropertyInfo* TypeInfo::find_property(std::string_view name) const {
    const auto it = std::ranges::find(properties_, name, &PropertyInfo::name);
    return it == properties_.end() ? nullptr : &*it;
}

const PropertyInfo& TypeInfo::get_property(std::string_view name) const {
    const auto* property = find_property(name);
    if (!property) throw std::out_of_range("Unknown property '" + std::string(name) + "' for '" + id_ + "'");
    return *property;
}

void TypeInfo::add_property(PropertyInfo property) {
    if (find_property(property.name())) {
        throw std::invalid_argument("Duplicate property '" + std::string(property.name()) + "' for '" + id_ + "'");
    }
    properties_.push_back(std::move(property));
}

const EnumValue* TypeInfo::find_value(std::string_view name) const {
    const auto it = std::ranges::find(values_, name, &EnumValue::name);
    return it == values_.end() ? nullptr : &*it;
}

const EnumValue& TypeInfo::get_value(std::string_view name) const {
    const auto* entry = find_value(name);
    if (!entry) throw std::out_of_range("Unknown enumerator '" + std::string(name) + "' for '" + id_ + "'");
    return *entry;
}

std::string_view TypeInfo::enum_name(ValueRef field) const {
    if (!is_enum_ || field.type() != native_type_) {
        throw std::invalid_argument("Enum type mismatch for '" + id_ + "'");
    }
    for (const auto& entry: values_) {
        if (entry.matches(field)) return entry.name();
    }
    throw std::out_of_range("Unregistered enum value for '" + id_ + "'");
}

const TypeInfo* Registry::find(std::string_view id) const {
    const auto it = std::ranges::find(types_, id, &TypeInfo::id);
    return it == types_.end() ? nullptr : &*it;
}

const TypeInfo* Registry::find(std::type_index native_type) const {
    const auto it = std::ranges::find(types_, native_type, &TypeInfo::native_type);
    return it == types_.end() ? nullptr : &*it;
}

const TypeInfo& Registry::get(std::string_view id) const {
    const auto* type = find(id);
    if (!type) {
        throw std::out_of_range("Unknown reflected type '" + std::string(id) + "'");
    }
    return *type;
}

const TypeInfo& Registry::get(std::type_index native_type) const {
    const auto* type = find(native_type);
    if (!type) throw std::out_of_range("Unregistered native type");
    return *type;
}

TypeInfo& Registry::add_type(std::string id, std::type_index native_type, bool is_enum) {
    if (id.empty()) {
        throw std::invalid_argument("Reflection type ID cannot be empty");
    }
    if (find(id)) {
        throw std::invalid_argument("Duplicate reflection type ID '" + id + "'");
    }
    if (const auto* existing = find(native_type)) {
        throw std::invalid_argument("Native type already registered as '" + std::string(existing->id()) + "'");
    }
    types_.push_back(TypeInfo(std::move(id), native_type, is_enum));
    return types_.back();
}

} // namespace vulcal::reflect
