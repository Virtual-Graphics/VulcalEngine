#include "vulcal_editor/settings/settings_storage.h"

#include "base/path_utils.h"
#include "base/uuid.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <fstream>
#include <memory>
#include <stdexcept>

namespace editor::settings {

std::filesystem::path user_directory() {
    std::unique_ptr<char, decltype(&SDL_free)> path(SDL_GetPrefPath("VulcalEngine", "Editor"), SDL_free);
    if (!path) throw std::runtime_error(std::string("Cannot locate editor settings: ") + SDL_GetError());
    return base::path_from_utf8(path.get());
}

std::string read(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot open " + base::path_to_utf8(path));
    input.exceptions(std::ios::badbit);
    return { std::istreambuf_iterator<char>(input), {} };
}

void write_atomic(const std::filesystem::path& path, std::string_view bytes) {
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path());
    auto temp = path;
    temp += "." + base::UUID::generate().to_string() + ".tmp";
    try {
        std::ofstream out;
        out.exceptions(std::ios::failbit | std::ios::badbit);
        out.open(temp, std::ios::binary | std::ios::trunc);
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        out.close();
        // Same filesystem. Never remove the previous file before replacement.
        std::filesystem::rename(temp, path);
    } catch (const std::exception& e) {
        std::error_code ignored;
        std::filesystem::remove(temp, ignored);
        throw std::runtime_error("Cannot save " + base::path_to_utf8(path) + ": " + e.what());
    }
}

bool AutoSave::due(float seconds, float delay) {
    if (!dirty_) return false;
    seconds = std::max(0.0f, seconds);
    idle_ += seconds;
    age_ += seconds;
    retry_ -= seconds;
    return retry_ <= 0 && (idle_ >= delay || age_ >= 30);
}

} // namespace editor::settings
