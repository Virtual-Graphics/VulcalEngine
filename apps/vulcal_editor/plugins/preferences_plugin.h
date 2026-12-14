#pragma once

#include "vulcal_editor/settings/preferences.h"

namespace editor {

class PluginRegistration;
class EditorContext;
class UIActions;

class PreferencesPlugin {
public:
    static constexpr auto id = "vulcal.preferences";
    static constexpr auto command = "edit.preferences";
    explicit PreferencesPlugin(Preferences& preferences) : preferences_(preferences) {}
    void register_editor(PluginRegistration& registration);

private:
    void draw(const EditorContext& ctx);
    void contents(UIActions& actions);
    void draw_section(const Preferences::Section& section, UIActions& actions);
    Preferences& preferences_;
    std::string search_;
    std::string category_;
    float work_width_ = 0;
    float work_height_ = 0;
    bool open_ = false;
    bool focus_ = false;
    bool focused_ = false;
};

} // namespace editor
