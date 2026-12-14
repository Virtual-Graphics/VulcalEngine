#pragma once

#include <functional>
#include <string>
#include <string_view>

namespace editor {

class EditorContext;
class UILayout;
class EditorRegistry;

using OperatorPreset = std::move_only_function<void(const EditorRegistry&, std::string_view, const EditorContext&)>;

enum class OperatorResult { Finished, Cancelled, Disabled, Pending };
enum class TransactionPolicy { None, Scene };
// An ActionMenu draws choices; the chosen operator owns execution and any transaction.
enum class Invoke { Execute, PropertiesDialog, Confirm, ActionMenu };

// Registration is declarative. Each call constructs its own native parameter
// object; only execute participates in an optional document transaction.
template<typename... Params>
struct OperatorDefinition {
    static_assert(sizeof...(Params) <= 1, "Group operator parameters in one native struct");
    using Predicate = std::function<bool(const EditorContext&)>;
    using Execute = std::function<OperatorResult(const EditorContext&, const Params&...)>;

    std::string id_;
    std::string label_;
    Predicate poll_;
    Execute execute_;
    Predicate checked_;
    std::string description_;
    std::string icon_;
    std::function<std::string(const EditorContext&)> context_label_;
    TransactionPolicy transaction_ = TransactionPolicy::None;
    Invoke invoke_ = Invoke::Execute;
    // Interactive initialization (including synchronous file selection). False cancels.
    std::function<bool(const EditorContext&, Params&...)> prepare_;
    std::function<void(UILayout&, const EditorContext&, Params&...)> draw_;
    std::function<bool(const EditorContext&, const Params&...)> ready_;
    std::string dialog_title_;
    std::string confirm_label_ = "OK";
};

using Operator = OperatorDefinition<>;

} // namespace editor
