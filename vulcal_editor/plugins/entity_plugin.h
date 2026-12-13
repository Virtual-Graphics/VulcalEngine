#pragma once

namespace editor {
class PluginRegistration;

struct EntityPlugin {
    static constexpr auto id = "vulcal.entity";
    void register_editor(PluginRegistration& registration);
};

} // namespace editor
