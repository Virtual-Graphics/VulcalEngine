#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <yaml-cpp/yaml.h>

namespace editor {

struct WorkspaceEntry {
    std::string id_;
    std::string name_;
};

// The ordered catalog owns names. Renaming never rewrites the layout or changes a project's reference.
struct WorkspaceCatalog {
    static constexpr auto builtin = "layout";
    std::vector<WorkspaceEntry> entries_{ { builtin, "Layout" } };
    std::string active_ = builtin;
    std::map<std::string, std::string> projects_;
    const WorkspaceEntry* find(std::string_view id) const;
    bool available(std::string_view name, std::string_view except = {}) const;
};

struct WorkspaceSnapshot {
    std::map<std::string, bool, std::less<>> visibility_;
    std::string layout_;
    // Opaque, immutable YAML per plugin, including unloaded plugins.
    std::map<std::string, YAML::Node, std::less<>> plugins_;
};

class WorkspaceStorage {
public:
    explicit WorkspaceStorage(std::filesystem::path root) : root_(std::move(root)) {}
    bool exists() const;
    WorkspaceCatalog catalog() const;
    void save_catalog(const WorkspaceCatalog& catalog) const;
    WorkspaceSnapshot load(std::string_view id) const;
    void save(std::string_view id, const WorkspaceSnapshot& snapshot) const;
    void erase(std::string_view id) const;

private:
    std::filesystem::path file(std::string_view id) const;
    std::filesystem::path root_;
};

} // namespace editor
