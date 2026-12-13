#pragma once

#include "vulcal_editor/history/edit_history.h"
#include "vulcal_editor/project/project_manager.h"
#include "scene/scene_schema.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace editor {

class EditorSession;
class PlaySession;
class Selection;

// Optional gesture information for tools that preview an edit over many frames.
// The document owns the snapshots, never the widget or the tool.
struct EditInteraction {
    std::string_view source_;
    bool active_ = false;
    bool cancelled_ = false;
    std::string_view label_;
};

// The edit document is the only mutation path for tools, actions and inspectors.
class SceneDocument {
    using Entity = vulcal::scene::Entity;
    using Binding = vulcal::scene::ComponentBinding;
    using Snapshot = vulcal::scene::ComponentSnapshot::Ptr;

public:
    SceneDocument(const SceneDocument&) = delete;
    SceneDocument& operator=(const SceneDocument&) = delete;

    enum class SaveResult {
        Saved,
        NeedsPath,
    };

    void set_scene(std::unique_ptr<vulcal::scene::Scene> scene);
    void new_scene();
    void open_scene(const std::filesystem::path& scene_file);
    SaveResult save_scene();
    void save_scene_as(std::filesystem::path scene_file);

    std::filesystem::path scene_dialog_directory() const;
    std::filesystem::path suggested_scene_name() const;

    Entity create_entity();
    void duplicate_entity(Entity source);
    void destroy_entity(Entity entity);

    // Revisions invalidate caches, including during preview and replay. Only
    // history states (not revision numbers) identify the saved document.
    std::uint64_t scene_revision() const { return scene_revision_; }
    bool scene_dirty() const { return history_.dirty() || (preview_ && preview_->changed_); }
    bool history_faulted() const { return history_.faulted(); }
    template<EditCallback F>
    EditDecision transaction(std::string label, F&& edit) {
        prepare_transaction();
        return history_.transaction(std::move(label), std::forward<F>(edit));
    }
    bool can_undo() const;
    bool can_redo() const;
    std::string_view undo_label() const;
    std::string_view redo_label() const;
    bool undo();
    bool redo();
    void finish_interaction();
    void cancel_interaction();
    void end_edit_frame();
    bool interacting() const { return preview_.has_value(); }

    template<typename Component>
    void set_component(Entity entity, Component value, const EditInteraction& interaction = {}) {
        static_assert(!std::is_same_v<Component, vulcal::scene::IDComponent>);
        require_edit_entity(entity);
        const auto& binding = std::is_same_v<Component, vulcal::scene::TagComponent>
                ? schema_.name_binding() : schema_.binding(typeid(Component));
        const auto& current = entity.get_component<Component>();
        if constexpr (std::equality_comparable<Component>) {
            if (current == value) return apply_edit(entity, binding, {}, interaction);
        }
        apply_edit(entity, binding, binding.capture(value), interaction);
    }

    bool component_occupied(const Binding& binding) const;
    void add_component(Entity entity, const Binding& binding);
    void remove_component(Entity entity, const Binding& binding);
    void edit_component(Entity entity, const Binding& binding, const Binding::Edit& edit,
                        const EditInteraction& interaction = {});

    template<typename Component>
    void add_component(Entity entity) { add_component(entity, schema_.binding(typeid(Component))); }

    template<typename Component>
    void remove_component(Entity entity) { remove_component(entity, schema_.binding(typeid(Component))); }

private:
    friend class EditorSession;
    friend class ProjectSession;
    SceneDocument(ProjectManager& project, Selection& selection, const PlaySession& play,
                  const vulcal::scene::SceneSchema& schema, std::size_t history_limit)
        : project_manager_(project), selection_(selection), play_(play), schema_(schema), history_(history_limit) {}

    struct Preview {
        base::UUID id_;
        std::string key_, source_, label_;
        Snapshot before_, after_;
        bool touched_ = false;
        bool changed_ = false;
    };

    vulcal::scene::Scene& scene() const;
    void require_edit_entity(Entity entity) const;
    void require_idle() const;
    void prepare_transaction();
    void reset_scene_document() noexcept;
    void mark_scene_changed() noexcept { ++scene_revision_; }
    Entity resolve(base::UUID id) const;
    const Binding& resolve(std::string_view key) const;
    const Binding& registered(const Binding& binding) const;
    base::UUID selected_id() const;
    void select_id(base::UUID id);
    Entity record_creation(Entity entity, std::string label);
    std::string component_name(const Binding& binding) const;
    void apply_edit(Entity entity, const Binding& binding, Snapshot after, const EditInteraction& interaction);
    EditRecord component_record(base::UUID id, const std::string& key, Snapshot before, Snapshot after);

    ProjectManager& project_manager_;
    Selection& selection_;
    const PlaySession& play_;
    const vulcal::scene::SceneSchema& schema_;
    std::uint64_t scene_revision_ = 0;
    EditHistory history_;
    std::optional<Preview> preview_;
};

} // namespace editor
