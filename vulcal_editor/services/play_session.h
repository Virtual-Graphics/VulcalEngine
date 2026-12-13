#pragma once

#include "script/script_runtime.h"

namespace editor {

class Selection;

class PlaySession {
public:
    explicit PlaySession(const vulcal::scene::SceneSchema& schema) : schema_(schema), scripts_(schema) {}

    void require_edit_mode() const;
    void start(vulcal::scene::Scene& edit, Selection& selection, const std::filesystem::path& project);
    void stop(vulcal::scene::Scene& edit, Selection& selection);
    void update(float seconds) { if (scripts_.running()) scripts_.update(seconds); }
    vulcal::scene::Scene* scene() { return runtime_.get(); }
    const vulcal::scene::Scene* scene() const { return runtime_.get(); }
    bool uses_primary_camera() const;

private:
    const vulcal::scene::SceneSchema& schema_;
    std::unique_ptr<vulcal::scene::Scene> runtime_;
    // Destroy scripts while their referenced entities are still alive, even on shutdown.
    vulcal::script::ScriptRuntime scripts_;
};

} // namespace editor
