#pragma once

#include "reflection/property_info.h"

#include <functional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <typeindex>
#include <utility>
#include <vector>

namespace vulcal::reflect {

// Keep the original enum in the operations instead of narrowing it to an integer.
class EnumValue {
public:
    template<typename Enum>
    requires std::is_enum_v<Enum>
    EnumValue(std::string name, Enum value)
        : name_(std::move(name)),
          matches_([value](ValueRef field) { return field.get<Enum>() == value; }),
          apply_([value](ValueRef field) { field.set(value); }) {}

    std::string_view name() const { return name_; }
    bool matches(ValueRef field) const { return matches_(field); }
    void apply(ValueRef field) const { apply_(field); }

private:
    std::string name_;
    std::function<bool(ValueRef)> matches_;
    std::function<void(ValueRef)> apply_;
};

class TypeInfo {
public:
    // Only the explicit ID is suitable for persistent use, not the native RTTI key.
    std::string_view id() const { return id_; }
    std::type_index native_type() const { return native_type_; }
    const Attributes& attributes() const { return attributes_; }
    std::span<const PropertyInfo> properties() const { return properties_; }
    const PropertyInfo* find_property(std::string_view name) const;
    const PropertyInfo& get_property(std::string_view name) const;

    bool is_enum() const { return is_enum_; }
    std::span<const EnumValue> values() const { return values_; }

    const EnumValue* find_value(std::string_view name) const;
    const EnumValue& get_value(std::string_view name) const;
    std::string_view enum_name(ValueRef field) const;

    template<typename Enum>
    requires std::is_enum_v<Enum>
    std::string_view enum_name(Enum value) const {
        return enum_name(ValueRef{ value });
    }

    template<typename Enum>
    requires std::is_enum_v<Enum>
    Enum enum_value(std::string_view name) const {
        Enum value{};
        get_value(name).apply(value);
        return value;
    }

private:
    friend class Registry;
    template<typename T>
    friend class TypeBuilder;

    TypeInfo(std::string id, std::type_index native_type, bool is_enum)
        : id_(std::move(id)),
          native_type_(native_type),
          is_enum_(is_enum) {}

    void add_property(PropertyInfo property);

    std::string id_;
    std::type_index native_type_;
    bool is_enum_;
    Attributes attributes_;
    std::vector<PropertyInfo> properties_;
    std::vector<EnumValue> values_;
};

} // namespace vulcal::reflect
