#include "vulcal_editor/services/play_session.h"
#include "vulcal_editor/services/selection.h"

namespace editor {

void PlaySession::require_edit_mode() const {
    if (runtime_) throw std::logic_error("Stop playing before editing or replacing the scene or project");
}

void PlaySession::start(vulcal::scene::Scene& edit, Selection& selection, const std::filesystem::path& project) {
    if (runtime_) return;
    auto copy = std::make_unique<vulcal::scene::Scene>(edit, schema_);
    try {
        // Scratch scenes can be previewed before a project provides a script root.
        if (!project.empty()) scripts_.start(*copy, project);
        selection.rebind(edit, *copy);
        runtime_ = std::move(copy);
    } catch (...) {
        scripts_.stop();
        throw;
    }
}

void PlaySession::stop(vulcal::scene::Scene& edit, Selection& selection) {
    if (!runtime_) return;
    scripts_.stop();
    selection.rebind(*runtime_, edit);
    runtime_.reset();
}

bool PlaySession::uses_primary_camera() const {
    if (!runtime_) return false;
    const auto cameras = runtime_->registry().view<const vulcal::scene::CameraComponent>();
    for (const auto entity: cameras) {
        if (cameras.get<const vulcal::scene::CameraComponent>(entity).primary_) return true;
    }
    return false;
}

} // namespace editor
