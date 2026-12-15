#pragma once

#include "reflection/type_info.h"

#include <concepts>
#include <deque>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <typeindex>
#include <utility>

namespace vulcal::reflect {

template<typename T>
class TypeBuilder {
public:
    template<typename Attribute>
    TypeBuilder& attribute(Attribute value) {
        type_.attributes_.add(std::move(value));
        return *this;
    }

    TypeBuilder& display_name(std::string name) { return attribute(DisplayName{ std::move(name) }); }
    TypeBuilder& category(std::string name) { return attribute(Category{ std::move(name) }); }

    template<typename Owner, typename Member, typename... Args>
    requires std::same_as<T, Owner> && std::is_member_object_pointer_v<Member Owner::*>
    TypeBuilder& property(std::string name, Member Owner::* member, Args... attributes) {
        type_.add_property(PropertyInfo(std::move(name), member, std::move(attributes)...));
        return *this;
    }

    TypeBuilder& value(std::string name, T value) requires std::is_enum_v<T> {
        if (name.empty()) throw std::invalid_argument("Enumerator name cannot be empty");
        for (const auto& entry: type_.values_) {
            if (entry.name() == name || entry.matches(value)) {
                throw std::invalid_argument("Duplicate enum name or value '" + name + "' for '" + type_.id_ + "'");
            }
        }
        type_.values_.emplace_back(std::move(name), value);
        return *this;
    }

private:
    friend class Registry;
    explicit TypeBuilder(TypeInfo& type) : type_(type) {}
    TypeInfo& type_;
};

// Registration is explicit and scoped to a registry. Complete it before sharing
// descriptors with readers. Types are enumerated in declaration order.
class Registry {
public:
    template<typename T>
    requires (std::is_class_v<T> || std::is_enum_v<T>) && std::same_as<T, std::remove_cv_t<T>>
    TypeBuilder<T> type(std::string id) {
        return TypeBuilder<T>(add_type(std::move(id), typeid(T), std::is_enum_v<T>));
    }

    const std::deque<TypeInfo>& types() const { return types_; }
    const TypeInfo* find(std::string_view id) const;
    const TypeInfo* find(std::type_index native_type) const;
    const TypeInfo& get(std::string_view id) const;
    const TypeInfo& get(std::type_index native_type) const;

    template<typename T>
    const TypeInfo* find() const { return find(typeid(T)); }

    template<typename T>
    const TypeInfo& get() const { return get(typeid(T)); }

private:
    TypeInfo& add_type(std::string id, std::type_index native_type, bool is_enum);

    // Registering another type must not invalidate an outstanding builder.
    std::deque<TypeInfo> types_;
};

} // namespace vulcal::reflect
