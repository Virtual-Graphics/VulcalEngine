#pragma once

#include "vulcal_editor/services/play_session.h"
#include "vulcal_editor/services/scene_document.h"
#include "vulcal_editor/services/selection.h"

namespace editor {

class ProjectSession;

// Long-lived state shared by every window of one editor instance.
class EditorSession {
public:
    EditorSession() : EditorSession(EditHistory::default_limit) {}
    explicit EditorSession(std::size_t history_limit)
        : document_(project_manager_, selection_, play_, schema_, history_limit) {}
    EditorSession(const EditorSession&) = delete;
    EditorSession& operator=(const EditorSession&) = delete;

    vulcal::scene::SceneSchema& schema() { return schema_; }
    const vulcal::scene::SceneSchema& schema() const { return schema_; }
    SceneDocument& document() { return document_; }
    const SceneDocument& document() const { return document_; }

    bool has_scene() const { return project_manager_.has_scene(); }
    vulcal::scene::Scene& scene();
    const vulcal::scene::Scene& scene() const;
    vulcal::scene::Entity selected_entity() const { return selection_.get(active_scene()); }
    void select(vulcal::scene::Entity entity) {
        if (selected_entity() != entity) document_.finish_interaction();
        selection_.set(active_scene(), entity);
    }

    bool can_edit_scene() const { return has_scene() && !playing() && !document_.history_faulted(); }
    bool playing() const { return play_.scene() != nullptr; }
    bool uses_primary_camera() const { return play_.uses_primary_camera(); }
    void begin_play();
    void end_play();
    void update_play(float seconds) { play_.update(seconds); }
    void require_edit_mode() const { play_.require_edit_mode(); }

    bool has_project() const { return project_manager_.has_project(); }
    std::filesystem::path project_directory() const { return project_manager_.current_project_dir(); }
    std::filesystem::path project_file() const { return project_manager_.current_project_file(); }
    std::filesystem::path assets_directory() const { return project_manager_.current_assets_dir(); }
    std::filesystem::path library_directory() const { return project_manager_.current_library_dir(); }
    std::filesystem::path build_directory() const { return project_manager_.current_build_dir(); }
    const ProjectInfo& project_info() const { return project_manager_.current_project_info(); }
    void set_build_info(BuildInfo info);

private:
    friend class ProjectSession;
    void activate_project(ProjectManager&& project) noexcept;
    const vulcal::scene::Scene* active_scene() const {
        return playing() ? play_.scene() : project_manager_.current_scene();
    }

    vulcal::scene::SceneSchema schema_;
    ProjectManager project_manager_{ schema_ };
    Selection selection_;
    PlaySession play_{ schema_ };
    SceneDocument document_;
};

} // namespace editor
