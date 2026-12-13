#pragma once

#include "vulcal_editor/editing/scene_interaction.h"
#include "vulcal_editor/history/edit_history.h"
#include "vulcal_editor/project/project_manager.h"
#include "scene/scene_schema.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace editor {

class EditorSession;
class PlaySession;
class Selection;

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
    bool has_scene_file() const { return !project_manager_.current_scene_file().empty(); }
    SaveResult save_scene();
    void save_scene_as(std::filesystem::path scene_file);

    std::filesystem::path scene_dialog_directory() const;
    std::filesystem::path suggested_scene_name() const;

    Entity create_entity();
    void duplicate_entity(Entity source);
    void destroy_entity(Entity entity);

    // Revisions invalidate caches, including during preview and replay. Only
    // history states (not revision numbers) identify the saved document.
    // A new editing context invalidates deferred calls, ordinary edits do not.
    std::uint64_t generation() const { return generation_; }
    std::uint64_t scene_revision() const { return scene_revision_; }
    bool scene_dirty() const;
    bool history_faulted() const { return history_.faulted(); }
    template<EditCallback F>
    EditDecision transaction(std::string label, F&& edit) {
        prepare_edit();
        return history_.transaction(std::move(label), std::forward<F>(edit));
    }
    bool can_undo() const;
    bool can_redo() const;
    std::string_view undo_label() const;
    std::string_view redo_label() const;
    bool undo();
    bool redo();
    [[nodiscard]] SceneInteraction begin_interaction(std::string label, std::string_view owner = {},
                                                     EditDecision on_unload = EditDecision::Cancel);
    void release_interaction(std::string_view owner);
    void finish_interaction();
    void cancel_interaction();
    void end_edit_frame();
    bool interacting() const { return preview_ != nullptr; }

    template<typename Component>
    void set_component(Entity entity, Component value, const EditInteraction& interaction = {}) {
        static_assert(!std::is_same_v<Component, vulcal::scene::IDComponent>);
        require_edit_entity(entity);
        const auto& binding = std::is_same_v<Component, vulcal::scene::TagComponent>
                ? schema_.name_binding() : schema_.binding(typeid(Component));
        submit_edit(entity, binding, interaction, [&]() -> Snapshot {
            if (interaction.cancelled_) return {};
            const auto& current = entity.get_component<Component>();
            if constexpr (std::equality_comparable<Component>) {
                if (current == value) return {};
            }
            return binding.capture(value);
        });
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
    friend class SceneInteraction;
    friend class ProjectSession;
    SceneDocument(ProjectManager& project, Selection& selection, const PlaySession& play,
                  const vulcal::scene::SceneSchema& schema, std::size_t history_limit)
        : project_manager_(project), selection_(selection), play_(play), schema_(schema), history_(history_limit) {}

    vulcal::scene::Scene& scene() const;
    void require_edit_entity(Entity entity) const;
    void require_idle() const;
    void prepare_edit();
    void reset_scene_document() noexcept;
    void mark_scene_changed() noexcept { ++scene_revision_; }
    Entity resolve(base::UUID id) const;
    const Binding& resolve(std::string_view key) const;
    const Binding& registered(const Binding& binding) const;
    base::UUID selected_id() const;
    void select_id(base::UUID id);
    Entity record_creation(Entity entity, std::string label);
    std::string component_name(const Binding& binding) const;
    template<typename Capture>
    void submit_edit(Entity entity, const Binding& binding, const EditInteraction& gesture, Capture&& capture) {
        Snapshot after;
        try {
            after = capture();
        } catch (...) {
            // A failed drawer must not turn the previous frame into an accepted edit.
            if (continues_gesture(entity, binding, gesture)) cancel_interaction();
            throw;
        }
        apply_edit(entity, binding, std::move(after), gesture);
    }
    bool continues_gesture(Entity entity, const Binding& binding, const EditInteraction& gesture) const;
    void update_preview(Entity entity, const Binding& binding, Snapshot after);
    void resolve_interaction(EditDecision decision);
    void apply_edit(Entity entity, const Binding& binding, Snapshot after, const EditInteraction& interaction);
    EditRecord component_record(base::UUID id, const std::string& key, Snapshot before, Snapshot after);

    ProjectManager& project_manager_;
    Selection& selection_;
    const PlaySession& play_;
    const vulcal::scene::SceneSchema& schema_;
    std::uint64_t generation_ = 0;
    std::uint64_t scene_revision_ = 0;
    EditHistory history_;
    std::shared_ptr<ScenePreview> preview_;
};

} // namespace editor
