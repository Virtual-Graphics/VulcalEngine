#pragma once

#include "reflection/attributes.h"
#include "reflection/value_ref.h"

#include <functional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <typeindex>
#include <utility>

namespace vulcal::reflect {

class PropertyInfo {
public:
    // Keep a typed pointer-to-member, not a byte offset or a pointer to an instance.
    template<typename Owner, typename Member, typename... Args>
    requires std::is_member_object_pointer_v<Member Owner::*>
    PropertyInfo(std::string name, Member Owner::* member, Args... attributes)
        : name_(std::move(name)),
          type_(typeid(Member)),
          bind_([member](ValueRef object) -> ValueRef {
              if (object.read_only()) return object.get<Owner>().*member;
              return object.mutable_value<Owner>().*member;
          }),
          native_const_(std::is_const_v<Member>)
    {
        static_assert(!std::is_same_v<std::remove_cv_t<Member>, ValueRef>, "Register the owning member, not a borrowed ValueRef");
        if (name_.empty()) {
            throw std::invalid_argument("Property name cannot be empty");
        }
        if (!member) {
            throw std::invalid_argument("Null member pointer for property '" + name_ + "'");
        }

        (attributes_.add(std::move(attributes)), ...);
    }

    std::string_view name() const { return name_; }
    std::type_index type() const { return type_; }
    const Attributes& attributes() const { return attributes_; }
    bool read_only() const { return native_const_ || attributes_.has<ReadOnly>(); }

    // Resolve the typed member pointer only after checking the owner's native type.
    ValueRef bind(ValueRef object) const {
        if (read_only()) object.writable_ = nullptr;
        return bind_(object);
    }

    template<typename Value>
    const Value& get(ValueRef object) const {
        return bind(object).get<Value>();
    }

    template<typename Owner, typename Value>
    requires (!std::is_const_v<Owner>)
    void set(Owner& object, const Value& value) const {
        bind(object).set(value);
    }

private:
    std::string name_;
    std::type_index type_;
    std::function<ValueRef(ValueRef)> bind_;
    bool native_const_;
    Attributes attributes_;
};

} // namespace vulcal::reflect
