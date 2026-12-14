#pragma once

namespace editor {

class PluginRegistration;

struct InspectorPlugin {
    static constexpr auto id = "vulcal.inspector";
    void register_editor(PluginRegistration& registration);
};

} // namespace editor
