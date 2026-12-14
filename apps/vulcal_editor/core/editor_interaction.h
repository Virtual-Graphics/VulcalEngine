#pragma once

#include "common/nfd/file_dialog.h"

#include <exception>
#include <functional>
#include <utility>

namespace editor {

// Platform-facing interactions shared by every plugin, scoped to one editor.
class EditorInteraction {
public:
    using Path = std::filesystem::path;
    using Filter = apps::nfd::FileFilter;
    struct Files {
        std::function<std::optional<Path>(const Filter&, const Path&)> open_file =
            [](const auto& filter, const auto& path) { return apps::nfd::open_file(filter, path); };
        std::function<std::optional<Path>(const Filter&, const Path&, const Path&)> save_file =
            [](const auto& filter, const auto& path, const auto& name) { return apps::nfd::save_file(filter, path, name); };
        std::function<std::optional<Path>(const Path&)> pick_folder = apps::nfd::pick_folder;
    };

    Files files;
    void report_error(std::string message) { error_ = std::move(message); }
    std::optional<std::string> take_error() { return std::exchange(error_, {}); }

    template<typename Operation>
    void run_guarded(Operation&& operation) {
        try {
            operation();
        } catch (const std::exception& error) {
            report_error(error.what());
        } catch (...) {
            report_error("Unknown editor operation error");
        }
    }

private:
    std::optional<std::string> error_;
};

} // namespace editor
