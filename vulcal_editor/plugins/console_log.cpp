#include "vulcal_editor/plugins/console_log.h"

#include <algorithm>
#include <stdexcept>
#include <string_view>

namespace editor {
namespace {

std::string message_text(std::string_view source) {
    auto size = std::min(source.size(), ConsoleLog::message_limit);
    const bool truncated = size < source.size();
    if (truncated) {
        size -= 3;
        // Never leave half a UTF-8 code point before the ellipsis.
        while (size && (static_cast<unsigned char>(source[size]) & 0xc0) == 0x80) --size;
    }
    std::string result(source.substr(0, size));
    std::replace(result.begin(), result.end(), '\0', ' ');
    if (truncated) result += "...";
    return result;
}

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 'a' - 'A') : c; }

} // namespace

ConsoleGroup ConsoleEntry::group() const {
    if (level_ <= spdlog::level::debug) return ConsoleGroup::Debug;
    if (level_ == spdlog::level::info) return ConsoleGroup::Info;
    if (level_ == spdlog::level::warn) return ConsoleGroup::Warning;
    return ConsoleGroup::Error;
}

std::string ConsoleEntry::text(bool timestamps) const {
    std::string result;
    if (timestamps) result = "[" + time_ + "] ";
    const auto label = spdlog::level::to_string_view(level_);
    result += '[';
    result.append(label.data(), label.size());
    return result + "] " + message_;
}

void ConsoleLog::sink_it_(const spdlog::details::log_msg& msg) {
    spdlog::memory_buf_t time;
    clock_.format(msg, time);
    entries_.push_back({ next_++, msg.level, std::string(time.data(), time.size()),
                         message_text({ msg.payload.data(), msg.payload.size() }) });
    const auto& entry = entries_.back();
    ++counts_[static_cast<std::size_t>(entry.group())];
    if (matches(entry)) visible_.push_back(&entry);
    trim();
}

void ConsoleLog::set_capacity(std::size_t limit) {
    if (!limit) throw std::invalid_argument("Console capacity must be positive");
    limit_ = limit;
    trim();
}

void ConsoleLog::trim() {
    while (entries_.size() > limit_) {
        const auto& oldest = entries_.front();
        if (!visible_.empty() && visible_.front() == &oldest) visible_.pop_front();
        --counts_[static_cast<std::size_t>(oldest.group())];
        entries_.pop_front();
    }
}

void ConsoleLog::clear() {
    visible_.clear();
    entries_.clear();
    counts_.fill(0);
}

bool ConsoleLog::matches(const ConsoleEntry& entry) const {
    const bool enabled[] = { filter_.debug_, filter_.info_, filter_.warnings_, filter_.errors_ };
    if (!enabled[static_cast<std::size_t>(entry.group())]) return false;
    const auto& query = filter_.search_;
    const auto& text = entry.message_;
    return query.empty() || std::search(text.begin(), text.end(), query.begin(), query.end(),
        [](char a, char b) { return lower(a) == lower(b); }) != text.end();
}

const std::deque<const ConsoleEntry*>& ConsoleLog::visible(const ConsoleState& state) {
    if (state != filter_) {
        filter_ = state;
        visible_.clear();
        for (const auto& entry: entries_) if (matches(entry)) visible_.push_back(&entry);
    }
    return visible_;
}

std::string ConsoleLog::copy_text(const ConsoleState& state) {
    std::string result;
    for (const auto* row: visible(state)) {
        if (!result.empty()) result += '\n';
        result += row->text(state.timestamps_);
    }
    return result;
}

} // namespace editor
