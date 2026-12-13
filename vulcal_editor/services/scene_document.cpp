#include "vulcal_editor/services/scene_document.h"
#include "vulcal_editor/services/play_session.h"
#include "vulcal_editor/services/selection.h"

#include "base/logger.h"
#include "base/string_utils.h"

namespace editor {

vulcal::scene::Scene& SceneDocument::scene() const {
    auto* scene = project_manager_.current_scene();
    if (!scene) throw std::logic_error("No scene is currently open");
    return *scene;
}

void SceneDocument::set_scene(std::unique_ptr<vulcal::scene::Scene> scene) {
    play_.require_edit_mode();
    project_manager_.set_scene(std::move(scene));
    reset_scene_document();
}

void SceneDocument::new_scene() {
    play_.require_edit_mode();
    set_scene(project_manager_.create_scene());
    base::log::debug("[editor] created a new scene and cleared selection");
}

void SceneDocument::open_scene(const std::filesystem::path& scene_file) {
    play_.require_edit_mode();
    project_manager_.open_scene(scene_file);
    reset_scene_document();
}

SceneDocument::SaveResult SceneDocument::save_scene() {
    play_.require_edit_mode();
    if (!project_manager_.has_scene()) throw std::logic_error("No scene is currently open");
    if (project_manager_.current_scene_file().empty()) {
        base::log::debug("[editor] scene has no file path; Save As is required");
        return SaveResult::NeedsPath;
    }
    project_manager_.save_scene();
    saved_scene_revision_ = scene_revision_;
    return SaveResult::Saved;
}

void SceneDocument::save_scene_as(std::filesystem::path scene_file) {
    play_.require_edit_mode();
    if (!base::has_extension(scene_file, ".vscene")) scene_file.replace_extension(".vscene");
    project_manager_.save_as_scene(scene_file);
    saved_scene_revision_ = scene_revision_;
}

void SceneDocument::reset_scene_document() noexcept {
    selection_.clear();
    mark_scene_changed();
    saved_scene_revision_ = scene_revision_;
}

std::filesystem::path SceneDocument::scene_dialog_directory() const {
    auto directory = project_manager_.current_scene_file().parent_path();
    if (directory.empty()) directory = project_manager_.current_project_dir();
    if (directory.empty()) directory = std::filesystem::current_path();
    return directory;
}

std::filesystem::path SceneDocument::suggested_scene_name() const {
    const auto scene_file = project_manager_.current_scene_file();
    return scene_file.empty() ? std::filesystem::path{ "Untitled.vscene" } : scene_file.filename();
}

vulcal::scene::Entity SceneDocument::create_entity() {
    play_.require_edit_mode();
    auto entity = scene().create_entity();
    mark_scene_changed();
    selection_.set(&scene(), entity);
    return entity;
}

void SceneDocument::duplicate_entity(vulcal::scene::Entity source) {
    require_edit_entity(source);

    auto duplicate = scene().duplicate_entity(source, schema_);
    mark_scene_changed();
    selection_.set(&scene(), duplicate);
}

void SceneDocument::destroy_entity(vulcal::scene::Entity entity) {
    require_edit_entity(entity);
    const bool selected = selection_.get(&scene()) == entity;
    scene().destroy_entity(entity);
    if (selected) selection_.clear();
    mark_scene_changed();
}

bool SceneDocument::component_occupied(const vulcal::scene::ComponentBinding& binding) const {
    using vulcal::scene::EnvironmentComponent;
    return binding.type_ == typeid(EnvironmentComponent) && !scene().registry().view<const EnvironmentComponent>().empty();
}

void SceneDocument::add_component(vulcal::scene::Entity entity, const vulcal::scene::ComponentBinding& binding) {
    require_edit_entity(entity);
    if (binding.required_ || component_occupied(binding)) throw std::logic_error("Cannot add this component");
    binding.attach_(entity);
    mark_scene_changed();
}

void SceneDocument::remove_component(vulcal::scene::Entity entity, const vulcal::scene::ComponentBinding& binding) {
    require_edit_entity(entity);
    if (!binding.find_(scene().registry(), entity.handle())) return;
    binding.remove_(entity);
    mark_scene_changed();
}

void SceneDocument::edit_component(vulcal::scene::Entity entity, const vulcal::scene::ComponentBinding& binding,
                                   const vulcal::scene::ComponentBinding::Edit& edit) {
    require_edit_entity(entity);
    if (auto draft = binding.draft(entity, edit)) {
        draft->restore(entity);
        mark_scene_changed();
    }
}

void SceneDocument::require_edit_entity(vulcal::scene::Entity entity) const {
    play_.require_edit_mode();
    if (!scene().contains(entity)) throw std::invalid_argument("Entity does not belong to the current scene");
}

} // namespace editor
