#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace editor::settings {

std::filesystem::path user_directory();
std::string read(const std::filesystem::path& path);
void write_atomic(const std::filesystem::path& path, std::string_view bytes);

// Frame-driven debounce, with a deadline even during continuous edits.
class AutoSave {
public:
    void mark_dirty() { dirty_ = true; idle_ = 0; }
    bool dirty() const { return dirty_; }
    bool due(float seconds, float delay = 2);
    void saved() { *this = {}; }
    void failed() { dirty_ = true; retry_ = 10; }

private:
    bool dirty_ = false;
    float idle_ = 0;
    float age_ = 0;
    float retry_ = 0;
};

} // namespace editor::settings
