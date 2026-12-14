#pragma once

#include <spdlog/details/null_mutex.h>
#include <spdlog/pattern_formatter.h>
#include <spdlog/sinks/base_sink.h>

#include <array>
#include <cstdint>
#include <deque>
#include <string>

namespace editor {

enum class ConsoleGroup { Debug, Info, Warning, Error };

// Only these preferences travel with a workspace, never the captured messages.
struct ConsoleState {
    std::string search_;
    bool debug_ = false;
    bool info_ = true;
    bool warnings_ = true;
    bool errors_ = true;
    bool timestamps_ = true;
    bool auto_scroll_ = true;
    bool operator==(const ConsoleState&) const = default;
};

struct ConsoleEntry {
    std::uint64_t id_;
    spdlog::level::level_enum level_;
    std::string time_;
    std::string message_;
    ConsoleGroup group() const;
    std::string text(bool timestamps) const;
};

// The synchronous editor logger and the UI run on the same thread. The sink
// owns its data and has no pointers back into a plugin, scene or ImGui context.
class ConsoleLog final : public spdlog::sinks::base_sink<spdlog::details::null_mutex> {
public:
    static constexpr std::size_t capacity = 2048;
    static constexpr std::size_t message_limit = 8192;
    void set_capacity(std::size_t limit);
    bool empty() const { return entries_.empty(); }
    std::size_t count(ConsoleGroup group) const { return counts_[static_cast<std::size_t>(group)]; }
    void clear();
    // Borrowed for one draw/copy operation. Appending to a deque keeps the other rows stable.
    const std::deque<const ConsoleEntry*>& visible(const ConsoleState& state);
    std::string copy_text(const ConsoleState& state);

private:
    void sink_it_(const spdlog::details::log_msg& msg) override;
    void flush_() override {}
    bool matches(const ConsoleEntry& entry) const;
    void trim();

    spdlog::pattern_formatter clock_{ "%T.%e", spdlog::pattern_time_type::local, "" };
    std::deque<ConsoleEntry> entries_;
    std::size_t limit_ = capacity;
    std::uint64_t next_ = 1;
    std::array<std::size_t, 4> counts_{};
    ConsoleState filter_;
    std::deque<const ConsoleEntry*> visible_;
};

} // namespace editor
