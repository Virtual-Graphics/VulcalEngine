#pragma once

#include "vulcal_editor/operators/operator.h"
#include "vulcal_editor/ui/ui_layout.h"

#include <memory>
#include <tuple>
#include <utility>

namespace editor {

// The erased boundary is an operation, not an owning reflection value. The
// registry destroys all outstanding calls before destroying their definitions.
class OperatorInvocation {
public:
    virtual ~OperatorInvocation() = default;
    virtual bool prepare(const EditorContext&) = 0;
    virtual void draw(UILayout&, const EditorContext&) = 0;
    virtual bool ready(const EditorContext&) const = 0;
    virtual OperatorResult execute(const EditorContext&) const = 0;
};

// Read-only metadata shared by menus, panels, shortcuts and operator dispatch.
struct OperatorInfo {
    std::string id_;
    std::string label_;
    Operator::Predicate poll_;
    Operator::Predicate checked_;
    std::string description_;
    std::string icon_;
    std::function<std::string(const EditorContext&)> context_label_;
    TransactionPolicy transaction_;
    Invoke invoke_;
    std::string dialog_title_;
    std::string confirm_label_;
    std::type_index parameter_type_;
    bool custom_draw_;
    bool has_prepare_;

    virtual ~OperatorInfo() = default;

protected:
    template<typename... Params>
    explicit OperatorInfo(OperatorDefinition<Params...>& op)
        : id_(std::move(op.id_)), label_(std::move(op.label_)), poll_(std::move(op.poll_)),
          checked_(std::move(op.checked_)), description_(std::move(op.description_)), icon_(std::move(op.icon_)),
          context_label_(std::move(op.context_label_)), transaction_(op.transaction_), invoke_(op.invoke_),
          dialog_title_(std::move(op.dialog_title_)), confirm_label_(std::move(op.confirm_label_)),
          parameter_type_(typeid(void)), custom_draw_(bool(op.draw_)), has_prepare_(bool(op.prepare_)) {
        ((parameter_type_ = typeid(Params)), ...);
        if (invoke_ == Invoke::ActionMenu) {
            if (!custom_draw_ || op.execute_ || op.ready_ || transaction_ != TransactionPolicy::None)
                throw std::invalid_argument("An action menu requires a drawer instead of execution callbacks: " + id_);
        } else if (!op.execute_) {
            throw std::invalid_argument("Missing operator execute callback: " + id_);
        }
    }

private:
    friend class EditorRegistry;
    virtual std::unique_ptr<OperatorInvocation> create() const = 0;
};

namespace detail {

template<typename... Params>
class RegisteredOperator final : public OperatorInfo {
    using Definition = OperatorDefinition<Params...>;
    struct Callbacks {
        typename Definition::Execute execute_;
        decltype(Definition::prepare_) prepare_;
        decltype(Definition::draw_) draw_;
        decltype(Definition::ready_) ready_;
    };
    struct Call final : OperatorInvocation {
        explicit Call(const Callbacks& op, Params... params) : op_(op), params_(std::move(params)...) {}
        bool prepare(const EditorContext& ctx) override {
            return !op_.prepare_ || std::apply([&](auto&... p) { return op_.prepare_(ctx, p...); }, params_);
        }
        void draw(UILayout& ui, const EditorContext& ctx) override {
            std::apply([&](auto&... p) {
                if (op_.draw_) op_.draw_(ui, ctx, p...);
                else (ui.properties(p), ...);
            }, params_);
        }
        bool ready(const EditorContext& ctx) const override {
            return !op_.ready_ || std::apply([&](const auto&... p) { return op_.ready_(ctx, p...); }, params_);
        }
        OperatorResult execute(const EditorContext& ctx) const override {
            return std::apply([&](const auto&... p) { return op_.execute_(ctx, p...); }, params_);
        }
        const Callbacks& op_;
        std::tuple<Params...> params_;
    };

public:
    explicit RegisteredOperator(Definition op)
        : OperatorInfo(op), callbacks_{ std::move(op.execute_), std::move(op.prepare_), std::move(op.draw_), std::move(op.ready_) } {}
    std::unique_ptr<OperatorInvocation> with_params(Params... params) const {
        return std::make_unique<Call>(callbacks_, std::move(params)...);
    }

private:
    std::unique_ptr<OperatorInvocation> create() const override { return with_params(Params{}...); }
    Callbacks callbacks_;
};

} // namespace detail
} // namespace editor
