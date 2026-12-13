#pragma once

#include <functional>
#include <string>

namespace editor {

class EditorContext;

enum class OperatorResult { Finished, Cancelled, Disabled };
enum class TransactionPolicy { None, Scene };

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
    // Optional contextual text for menus and tooltips. Toolbar geometry and
    // widget IDs remain stable as the target or document changes.
    std::function<std::string(const EditorContext&)> context_label_;
    // Only synchronous document edits participate. UI, files and Play are not reversible.
    TransactionPolicy transaction_ = TransactionPolicy::None;
};

} // namespace editor
