#include "vulcal_editor/editor_context.h"

#include "base/logger.h"
#include "base/string_utils.h"

#include <stdexcept>
#include <utility>

namespace editor {
namespace {

base::UUID selection_id(vulcal::scene::Entity entity) {
    return entity ? entity.get_component<vulcal::scene::IDComponent>().id_ : base::UUID{};
}

} // namespace

void EditorContext::require_edit_mode() const {
    if (playing()) throw std::logic_error("Stop playing before editing or replacing the scene or project");
}

bool EditorContext::uses_primary_camera() const {
    if (!playing()) return false;
    const auto cameras = scene().registry().view<const vulcal::scene::CameraComponent>();
    for (const auto entity: cameras) {
        if (cameras.get<const vulcal::scene::CameraComponent>(entity).primary_) return true;
    }
    return false;
}

void EditorContext::begin_play() {
    if (playing()) return;
    const auto id = selection_id(selected_entity());
    auto copy = std::make_unique<vulcal::scene::Scene>(scene(), schema_);
    selected_ = copy->find_by_id(id);
    runtime_scene_ = std::move(copy);
}

void EditorContext::replace_runtime_scene(std::unique_ptr<vulcal::scene::Scene> next_scene) {
    if (!playing() || !next_scene) return;
    selected_      = {};
    runtime_scene_ = std::move(next_scene);
}

void EditorContext::end_play() {
    if (!playing()) return;
    const auto id = selection_id(selected_entity());
    selected_ = project_manager_.current_scene()->find_by_id(id);
    runtime_scene_.reset();
}

vulcal::scene::Scene& EditorContext::scene() {
    auto* scene = playing() ? runtime_scene_.get() : project_manager_.current_scene();
    if (!scene) throw std::logic_error("No scene is currently open");
    return *scene;
}

const vulcal::scene::Scene& EditorContext::scene() const {
    const auto* scene = playing() ? runtime_scene_.get() : project_manager_.current_scene();
    if (!scene) throw std::logic_error("No scene is currently open");
    return *scene;
}

void EditorContext::set_scene(std::unique_ptr<vulcal::scene::Scene> scene) {
    require_edit_mode();
    project_manager_.set_scene(std::move(scene));
    reset_scene_document();
}

void EditorContext::new_scene() {
    require_edit_mode();
    set_scene(project_manager_.create_scene());
    base::log::debug("[editor] created a new scene and cleared selection");
}

void EditorContext::open_scene(const std::filesystem::path& scene_file) {
    require_edit_mode();
    project_manager_.open_scene(scene_file);
    reset_scene_document();
}

EditorContext::SaveResult EditorContext::save_scene() {
    require_edit_mode();
    if (!project_manager_.has_scene()) throw std::logic_error("No scene is currently open");
    if (project_manager_.current_scene_file().empty()) {
        base::log::debug("[editor] scene has no file path; Save As is required");
        return SaveResult::NeedsPath;
    }
    project_manager_.save_scene();
    saved_scene_revision_ = scene_revision_;
    return SaveResult::Saved;
}

void EditorContext::save_scene_as(std::filesystem::path scene_file) {
    require_edit_mode();
    if (!base::has_extension(scene_file, ".vscene")) scene_file.replace_extension(".vscene");
    project_manager_.save_as_scene(scene_file);
    saved_scene_revision_ = scene_revision_;
}

void EditorContext::activate_project(ProjectManager&& project) noexcept {
    project_manager_ = std::move(project);
    reset_scene_document();
}

void EditorContext::reset_scene_document() noexcept {
    selected_ = {};
    mark_scene_changed();
    saved_scene_revision_ = scene_revision_;
}

std::filesystem::path EditorContext::project_directory() const { return project_manager_.current_project_dir(); }

std::filesystem::path EditorContext::project_file() const { return project_manager_.current_project_file(); }

std::filesystem::path EditorContext::assets_directory() const { return project_manager_.current_assets_dir(); }

std::filesystem::path EditorContext::library_directory() const { return project_manager_.current_library_dir(); }

std::filesystem::path EditorContext::build_directory() const { return project_manager_.current_build_dir(); }

const ProjectInfo& EditorContext::project_info() const { return project_manager_.current_project_info(); }

void EditorContext::set_build_info(BuildInfo build_info) { project_manager_.set_build_info(std::move(build_info)); }

std::filesystem::path EditorContext::scene_dialog_directory() const {
    auto directory = project_manager_.current_scene_file().parent_path();
    if (directory.empty()) directory = project_manager_.current_project_dir();
    if (directory.empty()) directory = std::filesystem::current_path();
    return directory;
}

std::filesystem::path EditorContext::suggested_scene_name() const {
    const auto scene_file = project_manager_.current_scene_file();
    return scene_file.empty() ? std::filesystem::path{ "Untitled.vscene" } : scene_file.filename();
}

vulcal::scene::Entity EditorContext::selected_entity() const {
    const auto* scene = playing() ? runtime_scene_.get() : project_manager_.current_scene();
    return scene && scene->contains(selected_) ? selected_ : vulcal::scene::Entity{};
}

void EditorContext::select(vulcal::scene::Entity entity) {
    if (entity) {
        const auto* scene = playing() ? runtime_scene_.get() : project_manager_.current_scene();
        if (!scene || !scene->contains(entity)) throw std::invalid_argument("Entity belongs to a different scene");
    }
    const auto selection = entity ? entity : vulcal::scene::Entity{};
    if (selection != selected_) {
        if (selection) {
            base::log::trace("[editor] selected entity '{}' ({})", selection.get_component<vulcal::scene::TagComponent>().name_,
                             selection.get_component<vulcal::scene::IDComponent>().id_.to_string());
        } else {
            base::log::trace("[editor] cleared selection");
        }
    }
    selected_ = selection;
}

vulcal::scene::Entity EditorContext::create_entity(vulcal::scene::Entity parent) {
    require_edit_mode();
    if (parent) require_edit_entity(parent);
    auto entity = scene().create_entity();
    if (parent) scene().set_parent(entity, parent, false);
    mark_scene_changed();
    select(entity);
    return entity;
}

vulcal::scene::Entity EditorContext::create_primitive(vulcal::asset::BuiltinMeshType type, vulcal::scene::Entity parent) {
    require_edit_mode();
    if (parent) require_edit_entity(parent);
    auto entity = scene().create_entity(std::string{ vulcal::asset::builtin_mesh_name(type) });
    auto& renderer          = entity.add_component<vulcal::scene::MeshRendererComponent>();
    renderer.mesh_asset_id_ = vulcal::asset::builtin_mesh_id(type);
    if (parent) scene().set_parent(entity, parent, false);
    mark_scene_changed();
    select(entity);
    return entity;
}

std::vector<vulcal::scene::Entity> EditorContext::instantiate_prefab(const vulcal::asset::PrefabData& prefab,
                                                                     vulcal::scene::Entity parent) {
    require_edit_mode();
    if (parent) require_edit_entity(parent);
    auto roots = scene().instantiate_prefab(prefab, parent, schema_);
    mark_scene_changed();
    if (!roots.empty()) select(roots.front());
    return roots;
}

void EditorContext::set_parent(vulcal::scene::Entity child, vulcal::scene::Entity new_parent, bool keep_world_transform) {
    require_edit_entity(child);
    if (new_parent) require_edit_entity(new_parent);
    if (scene().parent_of(child) == new_parent) return;
    scene().set_parent(child, new_parent, keep_world_transform);
    mark_scene_changed();
}

void EditorContext::duplicate_selected_entity() {
    require_edit_mode();
    const auto source = selected_entity();
    if (!source) return;

    auto duplicate = scene().duplicate_entity(source, schema_);
    mark_scene_changed();
    select(duplicate);
}

void EditorContext::destroy_entity(vulcal::scene::Entity entity) {
    require_edit_mode();
    if (!entity) return;
    require_edit_entity(entity);
    const bool clear_selection = selected_ == entity || (selected_ && scene().is_ancestor_of(entity, selected_));
    scene().destroy_entity(entity);
    if (clear_selection) selected_ = {};
    mark_scene_changed();
}

bool EditorContext::component_occupied(const vulcal::scene::ComponentBinding& binding) const {
    using vulcal::scene::EnvironmentComponent;
    return binding.type_ == typeid(EnvironmentComponent) && !scene().registry().view<const EnvironmentComponent>().empty();
}

void EditorContext::add_component(vulcal::scene::Entity entity, const vulcal::scene::ComponentBinding& binding) {
    require_edit_entity(entity);
    if (binding.required_ || component_occupied(binding)) throw std::logic_error("Cannot add this component");
    binding.attach_(entity);
    mark_scene_changed();
}

void EditorContext::remove_component(vulcal::scene::Entity entity, const vulcal::scene::ComponentBinding& binding) {
    require_edit_entity(entity);
    if (!binding.find_(scene().registry(), entity.handle())) return;
    binding.remove_(entity);
    mark_scene_changed();
}

void EditorContext::edit_component(vulcal::scene::Entity entity, const vulcal::scene::ComponentBinding& binding,
                                   const vulcal::scene::ComponentBinding::Edit& edit) {
    require_edit_entity(entity);
    if (binding.edit_(entity, edit)) mark_scene_changed();
}

void EditorContext::require_edit_entity(vulcal::scene::Entity entity) const {
    require_edit_mode();
    if (!scene().contains(entity)) throw std::invalid_argument("Entity does not belong to the current scene");
}

} // namespace editor
