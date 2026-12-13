#include "vulcal_editor/services/scene_document.h"
#include "vulcal_editor/services/play_session.h"
#include "vulcal_editor/services/selection.h"

#include "base/logger.h"
#include "base/string_utils.h"

namespace editor {
using namespace vulcal::scene;

vulcal::scene::Scene& SceneDocument::scene() const {
    auto* scene = project_manager_.current_scene();
    if (!scene) throw std::logic_error("No scene is currently open");
    return *scene;
}

void SceneDocument::set_scene(std::unique_ptr<vulcal::scene::Scene> scene) {
    require_idle();
    project_manager_.set_scene(std::move(scene));
    reset_scene_document();
}

void SceneDocument::new_scene() {
    require_idle();
    set_scene(project_manager_.create_scene());
    base::log::debug("[editor] created a new scene and cleared selection");
}

void SceneDocument::open_scene(const std::filesystem::path& scene_file) {
    require_idle();
    project_manager_.open_scene(scene_file);
    reset_scene_document();
}

SceneDocument::SaveResult SceneDocument::save_scene() {
    require_idle();
    history_.require_healthy();
    if (!project_manager_.has_scene()) throw std::logic_error("No scene is currently open");
    if (project_manager_.current_scene_file().empty()) {
        base::log::debug("[editor] scene has no file path; Save As is required");
        return SaveResult::NeedsPath;
    }
    finish_interaction();
    project_manager_.save_scene();
    history_.mark_saved();
    return SaveResult::Saved;
}

void SceneDocument::save_scene_as(std::filesystem::path scene_file) {
    require_idle();
    history_.require_healthy();
    if (!base::has_extension(scene_file, ".vscene")) scene_file.replace_extension(".vscene");
    finish_interaction();
    project_manager_.save_as_scene(scene_file);
    history_.mark_saved();
}

void SceneDocument::reset_scene_document() noexcept {
    preview_.reset();
    history_.clear();
    selection_.clear();
    mark_scene_changed();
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

void SceneDocument::require_idle() const {
    play_.require_edit_mode();
    if (history_.busy()) throw std::logic_error("Cannot change documents, save or play during an edit transaction");
}

void SceneDocument::prepare_transaction() {
    play_.require_edit_mode();
    history_.require_healthy();
    finish_interaction();
}

bool SceneDocument::can_undo() const { return !play_.scene() && !preview_ && history_.can_undo(); }
bool SceneDocument::can_redo() const { return !play_.scene() && !preview_ && history_.can_redo(); }
std::string_view SceneDocument::undo_label() const { return can_undo() ? history_.undo_label() : std::string_view{}; }
std::string_view SceneDocument::redo_label() const { return can_redo() ? history_.redo_label() : std::string_view{}; }
bool SceneDocument::undo() { return can_undo() && history_.undo(); }
bool SceneDocument::redo() { return can_redo() && history_.redo(); }

Entity SceneDocument::resolve(base::UUID id) const {
    const auto entity = scene().find_by_id(id);
    if (!entity) throw std::logic_error("History target no longer exists");
    return entity;
}

const ComponentBinding& SceneDocument::resolve(std::string_view key) const {
    if (key == "name") return schema_.name_binding();
    const auto* binding = schema_.find_binding(key);
    if (!binding) throw std::logic_error("Missing scene component '" + std::string(key) + "'");
    return *binding;
}

const ComponentBinding& SceneDocument::registered(const Binding& binding) const {
    const auto& local = resolve(binding.key_);
    if (local.type_ != binding.type_) throw std::invalid_argument("Scene component key and type disagree");
    return local;
}

std::string SceneDocument::component_name(const Binding& binding) const {
    const auto& attributes = schema_.registry().get(binding.type_).attributes();
    if (const auto* name = attributes.find<vulcal::reflect::DisplayName>()) return name->value_;
    return binding.key_;
}

EditRecord SceneDocument::component_record(base::UUID id, const std::string& key, Snapshot before, Snapshot after) {
    // Null snapshots denote absence. Replay never retains a handle or binding
    // address: deletion, recreation and schema growth can invalidate both.
    const auto apply = [this, id, key](const Snapshot& value) {
        const auto entity = resolve(id);
        const auto& binding = resolve(key);
        if (value) value->restore(entity);
        else binding.remove_(entity);
        mark_scene_changed();
    };
    return { [apply, before] { apply(before); }, [apply, after] { apply(after); } };
}

void SceneDocument::edit_component(Entity entity, const Binding& type, const Binding::Edit& edit,
                                   const EditInteraction& interaction) {
    require_edit_entity(entity);
    const auto& binding = registered(type);
    auto draft = binding.draft(entity, edit);
    apply_edit(entity, binding, std::move(draft), interaction);
}

void SceneDocument::apply_edit(Entity entity, const Binding& binding, Snapshot after, const EditInteraction& interaction) {
    if (!after && !preview_) return;
    const auto id = entity.get_component<IDComponent>().id_;
    const bool continuing = preview_ && preview_->id_ == id && preview_->key_ == binding.key_ &&
                            preview_->source_ == interaction.source_;
    if (interaction.cancelled_) {
        if (continuing) cancel_interaction();
        return;
    }
    if (after && after->matches(entity)) after.reset();
    if (!after && !continuing) return;
    if (!continuing) {
        finish_interaction();
        auto before = binding.capture(binding.get_(entity));
        auto label = !interaction.label_.empty() ? std::string(interaction.label_)
                : binding.type_ == typeid(TagComponent) ? "Rename Entity" : "Edit " + component_name(binding);
        if (!interaction.active_) {
            history_.execute(std::move(label), component_record(id, binding.key_, before, after));
            return;
        }
        if (history_.busy() || interaction.source_.empty()) throw std::logic_error("Invalid continuous edit");
        preview_.emplace(Preview{ id, binding.key_, std::string(interaction.source_), std::move(label), before, {} });
    }
    preview_->touched_ = true;
    if (after) {
        try {
            after->restore(entity);
            preview_->after_ = std::move(after);
            preview_->changed_ = true;
            mark_scene_changed();
            preview_->changed_ = !preview_->before_->matches(entity);
        } catch (...) {
            cancel_interaction();
            throw;
        }
    }
    if (!interaction.active_) finish_interaction();
}

void SceneDocument::finish_interaction() {
    if (preview_ && preview_->changed_) {
        const auto& p = *preview_;
        history_.record_applied(p.label_, component_record(p.id_, p.key_, p.before_, p.after_));
    }
    preview_.reset();
}

void SceneDocument::cancel_interaction() {
    if (preview_ && preview_->changed_) {
        preview_->before_->restore(resolve(preview_->id_));
        mark_scene_changed();
    }
    preview_.reset();
}

void SceneDocument::end_edit_frame() {
    // A hidden window, collapsed component or removed drawer stops reporting.
    if (preview_ && !std::exchange(preview_->touched_, false)) finish_interaction();
}

void SceneDocument::require_edit_entity(Entity entity) const {
    play_.require_edit_mode();
    history_.require_healthy();
    if (!scene().contains(entity)) throw std::invalid_argument("Entity does not belong to the current scene");
}

} // namespace editor
