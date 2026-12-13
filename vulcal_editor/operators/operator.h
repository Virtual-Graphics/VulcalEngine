#pragma once

#include <functional>
#include <string>

namespace editor {

class EditorContext;

enum class OperatorResult { Finished, Cancelled, Disabled };

struct Operator {
    using Predicate = std::function<bool(const EditorContext&)>;
    using Execute = std::function<OperatorResult(const EditorContext&)>;

    std::string id_;
    std::string label_;
    Predicate poll_;
    Execute execute_;
    Predicate checked_;
    std::string description_;
    std::string icon_;
};

} // namespace editor
