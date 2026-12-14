#pragma once

#include "vulcal_editor/plugins/console_log.h"

#include <memory>

namespace spdlog { class logger; }

namespace editor {
class PluginRegistration;
class EditorContext;
class UILayout;

struct ConsolePreferences {
    std::uint32_t max_entries_ = ConsoleLog::capacity;
};

class ConsolePlugin {
public:
    static constexpr auto id = "vulcal.console";
    ConsolePlugin();
    explicit ConsolePlugin(std::shared_ptr<spdlog::logger> logger);
    ~ConsolePlugin();
    ConsolePlugin(const ConsolePlugin&) = delete;
    ConsolePlugin& operator=(const ConsolePlugin&) = delete;
    void register_editor(PluginRegistration& r);

private:
    void draw_tools(UILayout& ui, const EditorContext& ctx);
    void draw_messages();
    std::shared_ptr<spdlog::logger> logger_;
    std::shared_ptr<ConsoleLog> log_ = std::make_shared<ConsoleLog>();
    ConsoleState state_;
    ConsolePreferences preferences_;
    std::uint64_t selected_ = 0;
    std::uint64_t last_visible_ = 0;
    bool following_ = false;
};

} // namespace editor
