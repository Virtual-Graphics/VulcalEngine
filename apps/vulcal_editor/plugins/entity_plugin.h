#pragma once

#include <string>

namespace editor {
class PluginRegistration;

struct CreateEntityParams { std::string name_; };

struct EntityPlugin {
    static constexpr auto id = "vulcal.entity";
    void register_editor(PluginRegistration& registration);
};

} // namespace editor
