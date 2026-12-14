#include "vulcal_editor/core/editor_session.h"
#include "base/logger.h"

namespace editor {

void EditorSession::begin_play() {
    if (playing()) return;
    document_.require_idle();
    document_.prepare_edit();
    play_.start(scene(), selection_, project_directory());
    ++document_.generation_;
    if (!uses_primary_camera()) base::log::warn("[editor] scene has no primary camera; using the editor camera while playing");
}

void EditorSession::end_play() {
    if (!playing()) return;
    play_.stop(*project_manager_.current_scene(), selection_);
    ++document_.generation_;
}

vulcal::scene::Scene& EditorSession::scene() {
    auto* active = playing() ? play_.scene() : project_manager_.current_scene();
    if (!active) throw std::logic_error("No scene is currently open");
    return *active;
}

const vulcal::scene::Scene& EditorSession::scene() const {
    auto* active = active_scene();
    if (!active) throw std::logic_error("No scene is currently open");
    return *active;
}

void EditorSession::activate_project(ProjectManager&& project) noexcept {
    project_manager_ = std::move(project);
    document_.reset_scene_document();
}

void EditorSession::set_build_info(BuildInfo info) {
    require_edit_mode();
    project_manager_.set_build_info(std::move(info));
}

} // namespace editor
