#pragma once

#include "vulcal_editor/core/editor_session.h"
#include "vulcal_editor/core/editor_interaction.h"

#include <optional>

namespace editor {

class EditorRegistry;
class Workspace;
class Preferences;

// Borrows the session for a single poll or invocation. An explicit target (even
// an invalid one) never falls back to selection, e.g. in a row's context menu.
class EditorContext {
public:
    explicit EditorContext(EditorSession& session, std::optional<vulcal::scene::Entity> target = {})
        : session_(session), target_(target) {}

    const EditorRegistry& operators() const;
    EditorInteraction& interaction() const;
    Workspace& workspace() const;
    const Preferences& preferences() const;
    EditorSession& session() const { return session_; }
    SceneDocument& document() const { return session_.document(); }
    bool lost_target() const {
        return target_ && *target_ != vulcal::scene::Entity{} && (!session_.has_scene() || !session_.scene().contains(*target_));
    }
    vulcal::scene::Entity target_entity() const {
        if (!target_) return session_.selected_entity();
        return session_.has_scene() && session_.scene().contains(*target_) ? *target_ : vulcal::scene::Entity{};
    }

private:
    friend class EditorRegistry;
    const EditorRegistry* operators_ = nullptr;
    EditorSession& session_;
    std::optional<vulcal::scene::Entity> target_;
};

} // namespace editor
