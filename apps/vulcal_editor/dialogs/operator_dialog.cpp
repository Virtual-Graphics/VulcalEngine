#include "vulcal_editor/core/editor_registry.h"
#include "vulcal_editor/ui/operator_ui.h"
#include "vulcal_editor/ui/ui_scope.h"

#include <algorithm>
#include <imgui.h>

namespace editor {
namespace {

constexpr auto modal_flags = ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings;

void inline_error(const std::string& error, float width) {
    if (error.empty()) return;
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
    ImGui::TextColored({ 1.0f, 0.4f, 0.3f, 1.0f }, "%s", error.c_str());
    ImGui::PopTextWrapPos();
}

} // namespace

void EditorRegistry::draw_dialogs() {
    {
        DispatchScope guard(dispatch_depth_);
        for (const auto* hook: hooks_) {
            if (hook->tool_windows_) interaction_.run_guarded([&] { hook->tool_windows_(context()); });
        }
    }
    draw_operator_dialog();
    // Two ImGui modals opened at the same stack depth replace each other.
    // Keep failures inline while there is a draft instead of losing the form.
    if (pending_) return;
    constexpr auto title = "Operation Failed";
    if (auto error = interaction_.take_error()) {
        error_message_ = std::move(*error);
        ImGui::OpenPopup(title);
    }
    if (!ImGui::IsPopupOpen(title)) return;
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, { 0.5f, 0.5f });
    if (ImGui::BeginPopupModal(title, nullptr, modal_flags)) {
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 480.0f);
        ImGui::TextUnformatted(error_message_.c_str());
        ImGui::PopTextWrapPos();
        if (ImGui::Button("OK")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

void EditorRegistry::draw_operator_dialog() {
    require_idle();
    const auto* op = find(pending_operator());
    const auto title = op ? (op->dialog_title_.empty() ? op->label_ : op->dialog_title_) : std::string{};
    // A pending call can disappear outside an ImGui frame (unload, Play, replacement).
    // Close the old popup without ever calling its former plugin again.
    if (!open_dialog_.empty() && open_dialog_ != title) {
        if (ImGui::BeginPopupModal(open_dialog_.c_str(), nullptr, modal_flags)) {
            ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        open_dialog_.clear();
    }
    if (!op) return;
    if (open_dialog_.empty()) {
        ImGui::OpenPopup(title.c_str());
        open_dialog_ = title;
    }
    const auto* viewport = ImGui::GetMainViewport();
    const bool menu = op->invoke_ == Invoke::ActionMenu;
    if (menu) {
        const auto center = viewport->GetCenter();
        const float top = std::max(viewport->WorkPos.y, center.y - 12 * ImGui::GetFontSize());
        ImGui::SetNextWindowPos({ center.x, top }, ImGuiCond_Always, { 0.5f, 0.0f });
    } else {
        ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, { 0.5f, 0.5f });
    }
    const auto flags = menu ? modal_flags | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove : modal_flags;
    const float width = std::min((menu ? 38 : 30) * ImGui::GetFontSize(), viewport->WorkSize.x * 0.9f);
    const float outer_width = width + 2 * ImGui::GetStyle().WindowPadding.x;
    ImGui::SetNextWindowSizeConstraints({ outer_width, 0 }, { outer_width, viewport->WorkSize.y * 0.95f });
    if (!ImGui::BeginPopupModal(title.c_str(), nullptr, flags)) {
        if (!ImGui::IsPopupOpen(title.c_str())) {
            cancel_operator();
            open_dialog_.clear();
        }
        return;
    }
    const auto ctx = *resolve(*pending_);
    UIActions actions(*this, ctx);
    {
        ui::ScopeExit end{ [] { ImGui::EndPopup(); } };
        const bool submit = draw_dialog_contents(*op, ctx, actions, width);
        const bool escape = (menu || !ImGui::IsAnyItemActive()) && ImGui::IsKeyPressed(ImGuiKey_Escape, false);
        const bool cancel = (!menu && ImGui::Button("Cancel")) || escape;
        if (!submit && !cancel) return;
        if (menu || cancel) {
            cancel_operator();
        } else {
            try {
                confirm_operator();
            } catch (const std::exception& error) {
                pending_->error_ = error.what();
            } catch (...) {
                pending_->error_ = "Unknown editor operation error";
            }
        }
        if (pending_) return;
        ImGui::CloseCurrentPopup();
        open_dialog_.clear();
        if (!menu || cancel) return;
    }
    // Release both the draft and the ImGui popup before the next invoke. This
    // lets the choice open a property dialog, a native picker or another menu.
    interaction_.run_guarded([&] { actions.execute_pending(); });
}

bool EditorRegistry::draw_dialog_contents(const OperatorInfo& op, const EditorContext& ctx, UIActions& actions, float width) {
    try {
        DispatchScope scope(dispatch_depth_);
        UILayout ui(*operators_.at(op.id_).types_, actions);
        if (op.invoke_ == Invoke::Confirm && !op.custom_draw_) {
            ui.hint(op.description_.empty() ? "Confirm this operation?" : op.description_);
        } else {
            pending_->call_->draw(ui, ctx);
        }
        if (ui.changed()) pending_->error_.clear();
        const bool menu = op.invoke_ == Invoke::ActionMenu;
        if (!menu) actions.execute_pending();
        if (auto error = interaction_.take_error()) pending_->error_ = std::move(*error);
        inline_error(pending_->error_, width);
        const auto current = resolve(*pending_);
        if (menu) return actions.has_pending() && current && poll(op.id_, *current);

        ui.separator();
        bool submit = false;
        ui.enabled(current && poll(op.id_, *current) && pending_->call_->ready(*current), [&](UILayout& footer) {
            submit = footer.primary_button(op.confirm_label_.c_str());
        });
        ui.same_line();
        return submit;
    } catch (const std::exception& error) {
        pending_->error_ = error.what();
    } catch (...) {
        pending_->error_ = "Could not draw operator properties";
    }
    inline_error(pending_->error_, width);
    return false;
}

} // namespace editor
