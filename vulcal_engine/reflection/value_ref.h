#pragma once

#include <concepts>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <typeindex>

namespace vulcal::reflect {

// Non-owning view of an lvalue. Copies retain both the native type and the
// original write permission; no untyped pointer is exposed to consumers.
class ValueRef {
public:
    template<typename T>
    requires (std::is_lvalue_reference_v<T> &&
              std::is_object_v<std::remove_reference_t<T>> &&
             !std::is_volatile_v<std::remove_reference_t<T>> &&
             !std::same_as<std::remove_cvref_t<T>, ValueRef>)
    ValueRef(T&& value) noexcept
        : type_(typeid(T)),
          data_(std::addressof(value))
    {
        if constexpr (!std::is_const_v<std::remove_reference_t<T>>) {
            writable_ = std::addressof(value);
        }
    }

    std::type_index type() const { return type_; }
    bool read_only() const { return writable_ == nullptr; }
    ValueRef as_read_only() const {
        auto view = *this;
        view.writable_ = nullptr;
        return view;
    }

    template<typename T>
    const T& get() const {
        check_type<T>();
        return *static_cast<const T*>(data_);
    }

    template<typename T>
    void set(const T& value) const {
        mutable_value<T>() = value;
    }

private:
    friend class PropertyInfo;

    template<typename T>
    void check_type() const {
        if (type_ != typeid(T)) throw std::invalid_argument("Reflected value type mismatch");
    }

    template<typename T>
    T& mutable_value() const {
        check_type<T>();
        if (read_only()) throw std::logic_error("Cannot write a read-only reflected value");
        return *static_cast<T*>(writable_);
    }

    std::type_index type_;
    const void* data_;
    void* writable_ = nullptr;
};

} // namespace vulcal::reflect
