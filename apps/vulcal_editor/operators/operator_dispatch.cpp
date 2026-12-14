#include "vulcal_editor/core/editor_registry.h"

#include <algorithm>

namespace editor {
namespace {

bool enabled(const OperatorInfo& op, const EditorContext& context) {
    if (context.lost_target()) return false;
    if (op.transaction_ == TransactionPolicy::Scene && !context.session().can_edit_scene()) return false;
    return !op.poll_ || op.poll_(context);
}

} // namespace

const OperatorInfo* EditorRegistry::find(std::string_view id) const {
    auto it = operators_.find(id);
    return it == operators_.end() ? nullptr : it->second.op_;
}

ImGuiKeyChord EditorRegistry::shortcut(std::string_view id) const {
    auto it = std::ranges::find(bindings_, id, &KeyBinding::operator_id_);
    return it == bindings_.end() ? ImGuiKey_None : it->chord_;
}

std::string EditorRegistry::label(std::string_view id, const EditorContext& context) const {
    DispatchScope scope(dispatch_depth_);
    const auto* op = find(id);
    if (!op) return {};
    if (op->context_label_ && &context.session() == &session_) return op->context_label_(this->context(context.target_));
    return op->label_;
}

bool EditorRegistry::poll(std::string_view id, const EditorContext& context) const {
    DispatchScope scope(dispatch_depth_);
    const auto* op = find(id);
    return &context.session() == &session_ && op && enabled(*op, this->context(context.target_));
}

bool EditorRegistry::checked(std::string_view id, const EditorContext& context) const {
    DispatchScope scope(dispatch_depth_);
    const auto* op = find(id);
    return &context.session() == &session_ && op && op->checked_ && op->checked_(this->context(context.target_));
}

const EditorRegistry& EditorContext::operators() const {
    if (!operators_) throw std::logic_error("A standalone editor context has no operator host");
    return *operators_;
}

const Preferences& EditorContext::preferences() const { return operators().preferences(); }

Workspace& EditorContext::workspace() const { return operators().workspace(); }

EditorInteraction& EditorContext::interaction() const { return operators().interaction(); }

EditorContext EditorRegistry::context(std::optional<vulcal::scene::Entity> target) const {
    EditorContext ctx(session_, target);
    ctx.operators_ = this;
    return ctx;
}

OperatorResult EditorRegistry::execute(std::string_view id, const EditorContext& ctx) const {
    DispatchScope scope(dispatch_depth_);
    const auto* op = find(id);
    if (!op) throw std::invalid_argument("Unknown editor operator: " + std::string(id));
    if (&ctx.session() != &session_) return OperatorResult::Disabled;
    return run(*op, context(ctx.target_), *op->create());
}

OperatorResult EditorRegistry::run(const OperatorInfo& op, const EditorContext& ctx, const OperatorInvocation& call) const {
    if (op.invoke_ == Invoke::ActionMenu || !enabled(op, ctx) || !call.ready(ctx)) return OperatorResult::Disabled;
    const auto execute = [&] {
        const auto result = call.execute(ctx);
        if (result == OperatorResult::Pending) throw std::logic_error("Only invoke can return a pending operator");
        return result;
    };
    if (op.transaction_ == TransactionPolicy::None) return execute();

    // Record data, not this callback: redo works even after plugin removal.
    OperatorResult result = OperatorResult::Cancelled;
    ctx.document().transaction(op.label_, [&] {
        result = execute();
        return result == OperatorResult::Finished ? EditDecision::Commit : EditDecision::Cancel;
    });
    return result;
}

std::optional<EditorContext> EditorRegistry::resolve(const Pending& pending) const {
    if (pending.generation_ != session_.document().generation()) return {};
    vulcal::scene::Entity target;
    if (pending.target_) {
        target = session_.scene().find_by_id(*pending.target_);
        if (!target) return {};
    }
    // Even an empty target is frozen: never redirect a call to a later selection.
    return context(target);
}

OperatorResult EditorRegistry::invoke(std::string_view id, const EditorContext& ctx) const {
    DispatchScope scope(dispatch_depth_);
    const auto* op = find(id);
    if (!op) throw std::invalid_argument("Unknown editor operator: " + std::string(id));
    if (&ctx.session() != &session_) return OperatorResult::Disabled;
    return start(*op, context(ctx.target_), op->create(), op->has_prepare_);
}

OperatorResult EditorRegistry::start(const OperatorInfo& op, const EditorContext& ctx,
                                     std::unique_ptr<OperatorInvocation> call, bool prepare) const {
    if (op.invoke_ == Invoke::Execute && !prepare) return run(op, ctx, *call);
    if (!enabled(op, ctx)) return OperatorResult::Disabled;
    if (dispatch_depth_ == 1 && pending_ && !resolve(*pending_)) pending_.reset();
    if (op.invoke_ != Invoke::Execute && pending_) return OperatorResult::Disabled;
    const auto target = ctx.target_entity();
    Pending pending{ op.id_, session_.document().generation(), {}, std::move(call) };
    if (target) pending.target_ = target.get_component<vulcal::scene::IDComponent>().id_;
    if (prepare && !pending.call_->prepare(ctx)) return OperatorResult::Cancelled;
    // A native picker may pump platform events and invalidate the original context.
    const auto resolved = resolve(pending);
    if (!resolved) return OperatorResult::Disabled;
    if (op.invoke_ == Invoke::Execute) return run(op, *resolved, *pending.call_);
    if (pending_ || (prepare && !enabled(op, *resolved))) return OperatorResult::Disabled;
    pending_ = std::move(pending);
    return OperatorResult::Pending;
}

std::string_view EditorRegistry::pending_operator() const {
    if (!dispatch_depth_ && pending_ && !resolve(*pending_)) {
        DispatchScope scope(dispatch_depth_);
        pending_.reset();
    }
    return pending_ ? std::string_view(pending_->id_) : std::string_view{};
}

void EditorRegistry::cancel_operator() const {
    require_idle();
    DispatchScope scope(dispatch_depth_);
    pending_.reset();
}

OperatorResult EditorRegistry::confirm_operator() const {
    require_idle();
    DispatchScope scope(dispatch_depth_);
    if (!pending_) return OperatorResult::Disabled;
    const auto ctx = resolve(*pending_);
    // Retain the native draft on exceptions so the user can correct and retry.
    const auto result = ctx ? run(*find(pending_->id_), *ctx, *pending_->call_) : OperatorResult::Disabled;
    pending_.reset();
    return result;
}

} // namespace editor
