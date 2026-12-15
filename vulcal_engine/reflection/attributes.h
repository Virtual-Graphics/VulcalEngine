#pragma once

#include <any>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vulcal::reflect {

struct DisplayName {
    std::string value_;
};
struct Category {
    std::string value_;
};
struct Range {
    double min_;
    double max_;
};
struct Step {
    double value_;
};
struct Color {};
struct Hidden {};
// Field access and structural operations are independent opt-ins.
struct Script {
    bool read_only_ = false;
};
struct ScriptAttachable {};
struct Transient {};
struct ReadOnly {};

// Metadata is owned by its descriptor. Consumers may define their own attribute
// types without extending a central enum or depending on an editor API.
class Attributes {
public:
    template<typename T>
    const T* find() const {
        for (const auto& value: values_) {
            if (const auto* attribute = std::any_cast<T>(&value)) return attribute;
        }
        return nullptr;
    }

    template<typename T>
    bool has() const { return find<T>() != nullptr; }

    template<typename T>
    void add(T value) {
        if (has<T>()) throw std::invalid_argument("Duplicate reflection attribute");
        values_.emplace_back(std::move(value));
    }

private:
    std::vector<std::any> values_;
};

} // namespace vulcal::reflect
