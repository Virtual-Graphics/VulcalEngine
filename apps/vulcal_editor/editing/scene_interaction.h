#pragma once

#include "scene/scene_schema.h"
#include "vulcal_editor/history/edit_history.h"

#include <memory>
#include <string_view>
#include <vector>

namespace editor {

class SceneDocument;
struct ScenePreview;

// A single widget can report its gesture each frame without storing a handle.
struct EditInteraction {
    std::string_view source_;
    bool active_ = false;
    bool cancelled_ = false;
    std::string_view label_;
    std::string_view owner_;
    std::vector<std::string_view> contributors_;
    EditDecision on_unload_ = EditDecision::Commit;
};

// Move-only tool handle. The document owns all snapshots. A handle expires on
// document transitions and cannot affect a later gesture, even in the same scene.
class SceneInteraction {
public:
    SceneInteraction() = default;
    SceneInteraction(SceneInteraction&&) noexcept = default;
    SceneInteraction& operator=(SceneInteraction&& other) noexcept;
    ~SceneInteraction();
    bool active() const { return !preview_.expired(); }

    template<typename Component>
    void set_component(vulcal::scene::Entity entity, const Component& value) {
        static_assert(!std::is_same_v<Component, vulcal::scene::IDComponent>);
        set_value(entity, value);
    }
    void edit_component(vulcal::scene::Entity entity, const vulcal::scene::ComponentBinding& type,
                        const vulcal::scene::ComponentBinding::Edit& edit);
    void commit();
    void cancel();

private:
    friend class SceneDocument;
    explicit SceneInteraction(const std::shared_ptr<ScenePreview>& preview) : preview_(preview) {}
    SceneDocument& document() const;
    void set_value(vulcal::scene::Entity entity, vulcal::reflect::ValueRef value);
    std::weak_ptr<ScenePreview> preview_;
};

} // namespace editor
