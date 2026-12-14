#include "vulcal_editor/workspace/workspace_storage.h"
#include "vulcal_editor/settings/settings_storage.h"

#include <algorithm>
#include <cstdint>
#include <stdexcept>

namespace editor {
namespace {

void require(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(message);
}

void validate_id(std::string_view id) {
    require(id == WorkspaceCatalog::builtin || (!id.empty() && id.size() <= 20 &&
            id.find_first_not_of("0123456789") == std::string_view::npos), "Invalid workspace ID");
}

// Detect truncated or accidentally edited backend data before passing it to ImGui.
std::uint32_t checksum(std::string_view bytes) {
    std::uint32_t result = 2166136261u;
    for (unsigned char c: bytes) result = (result ^ c) * 16777619u;
    return result;
}

} // namespace

const WorkspaceEntry* WorkspaceCatalog::find(std::string_view id) const {
    auto it = std::ranges::find(entries_, id, &WorkspaceEntry::id_);
    return it == entries_.end() ? nullptr : &*it;
}

bool WorkspaceCatalog::available(std::string_view name, std::string_view except) const {
    if (name.empty() || name.size() > 80 || name.front() == ' ' || name.back() == ' ' || name.contains("##") ||
        std::ranges::any_of(name, [](unsigned char c) { return c < 32; })) return false;
    return std::ranges::none_of(entries_, [&](const auto& e) { return e.id_ != except && e.name_ == name; });
}

std::filesystem::path WorkspaceStorage::file(std::string_view id) const {
    validate_id(id);
    return root_ / "workspaces" / (std::string(id) + ".yaml");
}

bool WorkspaceStorage::exists() const { return std::filesystem::exists(root_ / "session.yaml"); }

WorkspaceCatalog WorkspaceStorage::catalog() const {
    const auto doc = YAML::Load(settings::read(root_ / "session.yaml"));
    require(doc["version"].as<int>() == 1 && doc["workspaces"].IsSequence(), "Invalid editor session");
    WorkspaceCatalog result;
    result.entries_.clear();
    for (const auto& item: doc["workspaces"]) {
        WorkspaceEntry entry{ item["id"].as<std::string>(), item["name"].as<std::string>() };
        validate_id(entry.id_);
        require(!result.find(entry.id_) && result.available(entry.name_), "Invalid or duplicate workspace");
        result.entries_.push_back(std::move(entry));
    }
    result.active_ = doc["active_workspace"].as<std::string>();
    require(result.find(WorkspaceCatalog::builtin) && result.find(result.active_), "Missing default or active workspace");
    result.projects_ = doc["projects"].as<decltype(result.projects_)>();
    for (const auto& [key, id]: result.projects_) require(result.find(id) != nullptr, "Unknown project workspace");
    return result;
}

void WorkspaceStorage::save_catalog(const WorkspaceCatalog& catalog) const {
    YAML::Node doc;
    doc["version"] = 1;
    doc["active_workspace"] = catalog.active_;
    for (const auto& entry: catalog.entries_) {
        YAML::Node item;
        item["id"] = entry.id_;
        item["name"] = entry.name_;
        doc["workspaces"].push_back(item);
    }
    doc["projects"] = catalog.projects_;
    settings::write_atomic(root_ / "session.yaml", YAML::Dump(doc));
}

WorkspaceSnapshot WorkspaceStorage::load(std::string_view id) const {
    const auto doc = YAML::Load(settings::read(file(id)));
    require(doc["version"].as<int>() == 1 && doc["id"].as<std::string>() == id, "Invalid workspace file");
    WorkspaceSnapshot snapshot;
    const auto layout = doc["layout"];
    snapshot.layout_ = layout["data"].as<std::string>();
    require(layout["backend"].as<std::string>() == "imgui" && layout["checksum"].as<std::uint32_t>() == checksum(snapshot.layout_) &&
            !snapshot.layout_.contains('\0'), "Invalid workspace layout");
    require(doc["windows"].IsMap() && doc["plugins"].IsMap(), "Invalid workspace settings");
    for (const auto& item: doc["windows"]) snapshot.visibility_.emplace(item.first.as<std::string>(), item.second.as<bool>());
    for (const auto& item: doc["plugins"]) snapshot.plugins_.emplace(item.first.as<std::string>(), item.second);
    return snapshot;
}

void WorkspaceStorage::save(std::string_view id, const WorkspaceSnapshot& snapshot) const {
    YAML::Node doc;
    doc["version"] = 1;
    doc["id"] = std::string(id);
    doc["windows"] = YAML::Node(YAML::NodeType::Map);
    for (const auto& [key, visible]: snapshot.visibility_) doc["windows"][key] = visible;
    doc["plugins"] = YAML::Node(YAML::NodeType::Map);
    for (const auto& [key, data]: snapshot.plugins_) doc["plugins"][key] = data;
    doc["layout"]["backend"] = "imgui";
    doc["layout"]["checksum"] = checksum(snapshot.layout_);
    doc["layout"]["data"] = snapshot.layout_;
    settings::write_atomic(file(id), YAML::Dump(doc));
}

void WorkspaceStorage::erase(std::string_view id) const { std::filesystem::remove(file(id)); }

} // namespace editor
