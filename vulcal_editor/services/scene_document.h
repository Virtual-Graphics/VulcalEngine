#pragma once

#include "vulcal_editor/project/project_manager.h"
#include "scene/scene_schema.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>

namespace editor {

class EditorSession;
class PlaySession;
class Selection;

// The edit document is the only mutation path for tools, actions and inspectors.
class SceneDocument {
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

    vulcal::scene::Entity create_entity();
    void duplicate_entity(vulcal::scene::Entity source);
    void destroy_entity(vulcal::scene::Entity entity);

    // Advances for document replacement and successful edits, including edits
    // across frames of an active widget. Selection and Play do not change it.
    std::uint64_t scene_revision() const { return scene_revision_; }
    bool scene_dirty() const { return scene_revision_ != saved_scene_revision_; }

    template<typename Component>
    void set_component(vulcal::scene::Entity entity, Component value) {
        static_assert(!std::is_same_v<Component, vulcal::scene::IDComponent>);
        require_edit_entity(entity);
        auto& current = scene().get_component<Component>(entity);
        if (current == value) return;
        current = std::move(value);
        mark_scene_changed();
    }

    bool component_occupied(const vulcal::scene::ComponentBinding& binding) const;
    void add_component(vulcal::scene::Entity entity, const vulcal::scene::ComponentBinding& binding);
    void remove_component(vulcal::scene::Entity entity, const vulcal::scene::ComponentBinding& binding);
    void edit_component(vulcal::scene::Entity entity, const vulcal::scene::ComponentBinding& binding,
                        const vulcal::scene::ComponentBinding::Edit& edit);

    template<typename Component>
    void add_component(vulcal::scene::Entity entity) { add_component(entity, schema_.binding(typeid(Component))); }

    template<typename Component>
    void remove_component(vulcal::scene::Entity entity) { remove_component(entity, schema_.binding(typeid(Component))); }

private:
    friend class EditorSession;
    SceneDocument(ProjectManager& project, Selection& selection, const PlaySession& play,
                  const vulcal::scene::SceneSchema& schema)
        : project_manager_(project), selection_(selection), play_(play), schema_(schema) {}

    vulcal::scene::Scene& scene() const;
    void require_edit_entity(vulcal::scene::Entity entity) const;
    void reset_scene_document() noexcept;
    void mark_scene_changed() noexcept { ++scene_revision_; }

    ProjectManager& project_manager_;
    Selection& selection_;
    const PlaySession& play_;
    const vulcal::scene::SceneSchema& schema_;
    std::uint64_t scene_revision_ = 0;
    std::uint64_t saved_scene_revision_ = 0;
};

} // namespace editor
