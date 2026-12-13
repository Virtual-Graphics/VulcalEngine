#pragma once

namespace editor {

class PluginRegistration;

struct HierarchyPlugin {
    static constexpr auto id = "vulcal.hierarchy";
    void register_editor(PluginRegistration& registration);
};

} // namespace editor
