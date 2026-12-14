#include "vulcal_editor/workspace/workspace.h"

#include "base/logger.h"
#include "base/path_utils.h"
#include "base/profiler.h"
#include "base/uuid.h"
#include "vulcal_editor/core/editor_registry.h"

#include <algorithm>
#include <imgui_internal.h>
#include <sstream>
#include <utility>

namespace editor {
namespace {

WorkspaceSnapshot import_legacy(const std::filesystem::path& path) {
    WorkspaceSnapshot snapshot;
    std::istringstream ini(settings::read(path));
    bool visibility = false;
    for (std::string line; std::getline(ini, line);) {
        if (line.ends_with('\r')) line.pop_back();
        if (line.starts_with('[')) visibility = line == "[VulcalWorkspace][Windows]";
        if (!visibility) snapshot.layout_ += line + '\n';
        else if (line.ends_with("=0") || line.ends_with("=1"))
            snapshot.visibility_[line.substr(0, line.size() - 2)] = line.back() == '1';
    }
    return snapshot;
}

std::string project_key(const EditorSession& session) {
    return session.has_project() ? base::path_to_utf8(std::filesystem::absolute(session.project_file()).lexically_normal()) : std::string{};
}

} // namespace

void Workspace::initialize(const std::filesystem::path& root, const std::filesystem::path& legacy) {
    registry_.require_idle();
    if (root.empty()) return; // Embedded editors and tests can opt into memory-only workspaces.
    WorkspaceStorage files(root);
    if (files.exists()) {
        auto catalog = files.catalog();
        auto snapshot = files.load(catalog.active_);
        catalog_ = std::move(catalog);
        restore(std::move(snapshot));
    } else {
        if (!legacy.empty() && std::filesystem::is_regular_file(legacy)) restore(import_legacy(legacy));
        catalog_dirty_ = true;
        mark_dirty();
    }
    // A failed load must not overwrite the user's files on shutdown.
    storage_ = std::move(files);
}

void Workspace::restore_plugin(const std::string& id, const PluginRegistration& registration) {
    if (!registration.state_) return;
    auto it = current_.plugins_.find(id);
    const auto& restore = registration.state_->restore_;
    try {
        restore(registration.types_, it == current_.plugins_.end() ? nullptr : &it->second);
    } catch (const std::exception& error) {
        restore(registration.types_, nullptr);
        base::log::warn("[workspace] {}: {}. Using defaults.", id, error.what());
        registry_.interaction().report_error("Workspace state for " + id + ": " + error.what() + ". Using defaults.");
    }
}

void Workspace::capture_plugin(const std::string& id, const PluginRegistration& registration) {
    if (!registration.state_) return;
    auto data = registration.state_->capture_(registration.types_);
    current_.plugins_.erase(id);
    current_.plugins_.emplace(id, std::move(data));
    mark_dirty();
}

WorkspaceSnapshot Workspace::capture() const {
    EditorRegistry::DispatchScope guard(registry_.dispatch_depth_);
    auto snapshot = current_;
    for (const auto& plugin: registry_.plugins_) {
        const auto& registration = plugin->registration_;
        if (!registration.state_) continue;
        snapshot.plugins_.erase(plugin->id_);
        snapshot.plugins_.emplace(plugin->id_, registration.state_->capture_(registration.types_));
    }
    if (reset_) snapshot.layout_.clear();
    else if (ImGui::GetCurrentContext() && ImGui::GetFrameCount() > 0) {
        std::size_t size = 0;
        const auto* bytes = ImGui::SaveIniSettingsToMemory(&size);
        snapshot.layout_.assign(bytes, size);
    }
    return snapshot;
}

void Workspace::restore(WorkspaceSnapshot snapshot) {
    EditorRegistry::DispatchScope guard(registry_.dispatch_depth_);
    current_ = std::move(snapshot);
    reset_ = current_.layout_.empty();
    dock_revision_.reset();
    if (ImGui::GetCurrentContext()) {
        ImGui::ClearIniSettings();
        ImGui::LoadIniSettingsFromMemory(current_.layout_.c_str(), current_.layout_.size());
        ImGui::GetIO().WantSaveIniSettings = false;
    }
    for (const auto& plugin: registry_.plugins_) restore_plugin(plugin->id_, plugin->registration_);
}

void Workspace::flush() {
    VULCAL_PROFILE_SCOPE();
    registry_.require_idle();
    try {
        auto snapshot = capture();
        if (storage_) {
            storage_->save(catalog_.active_, snapshot);
            if (catalog_dirty_) storage_->save_catalog(catalog_);
        } else {
            memory_[catalog_.active_] = snapshot;
        }
        current_ = std::move(snapshot);
        catalog_dirty_ = false;
        save_.saved();
        error_reported_ = false;
    } catch (...) {
        save_.failed();
        throw;
    }
}

void Workspace::request(WorkspaceRequest request) {
    if (busy()) throw std::logic_error("A workspace change is already queued");
    if (request.id_.empty()) request.id_ = catalog_.active_;
    if (!catalog_.find(request.id_)) throw std::invalid_argument("Unknown workspace");
    using enum WorkspaceAction;
    if (request.action_ == Delete && request.id_ == WorkspaceCatalog::builtin)
        throw std::invalid_argument("Cannot delete the built-in workspace");
    if ((request.action_ == New || request.action_ == Duplicate || request.action_ == Rename) &&
        !catalog_.available(request.name_, request.action_ == Rename ? request.id_ : std::string{}))
        throw std::invalid_argument("Invalid or duplicate workspace name");
    request_ = std::move(request);
}

void Workspace::apply(const WorkspaceRequest& request) {
    using enum WorkspaceAction;
    const auto& [action, id, name] = request;
    const auto load = [&](const std::string& key) { return storage_ ? storage_->load(key) : memory_.at(key); };
    auto next = catalog_;
    std::optional<WorkspaceSnapshot> target;
    if (action == Switch) {
        if (id == next.active_) return;
        target = load(id);
        next.active_ = id;
    } else if (action == Rename) {
        std::ranges::find(next.entries_, id, &WorkspaceEntry::id_)->name_ = name;
    } else if (action == Delete) {
        if (id == next.active_) {
            next.active_ = WorkspaceCatalog::builtin;
            target = load(next.active_);
        }
        std::erase_if(next.entries_, [&](const auto& entry) { return entry.id_ == id; });
        std::erase_if(next.projects_, [&](const auto& pair) { return pair.second == id; });
    }
    // Validate the destination first. Publishing the new catalog is the commit
    // point: a failed save cannot silently discard or switch the live layout.
    flush();
    if (action == Save) return;
    if (action == New || action == Duplicate) {
        if (action == New) target.emplace();
        else target = id == catalog_.active_ ? current_ : load(id);
        next.active_ = base::UUID::generate().to_string();
        next.entries_.push_back({ next.active_, name });
        if (storage_) storage_->save(next.active_, *target);
        else memory_[next.active_] = *target;
    } else if (action == Reset) {
        if (storage_) storage_->save(id, {});
        else memory_[id] = {};
        if (id == next.active_) restore({});
        return;
    }
    if (!project_.empty()) next.projects_[project_] = next.active_;
    if (storage_) storage_->save_catalog(next);
    catalog_ = std::move(next);
    if (target) restore(std::move(*target));
    if (action == Delete) {
        if (storage_) storage_->erase(id);
        else memory_.erase(id);
    }
}

void Workspace::change_project(std::string project) {
    project_ = std::move(project);
    if (project_.empty()) return;
    const auto [it, inserted] = catalog_.projects_.try_emplace(project_, catalog_.active_);
    if (inserted) {
        catalog_dirty_ = true;
        mark_dirty();
    } else if (it->second != catalog_.active_) {
        apply({ WorkspaceAction::Switch, it->second });
    }
}

void Workspace::update(float seconds) {
    registry_.require_idle();
    auto* gui = ImGui::GetCurrentContext();
    if (gui && std::exchange(gui->IO.WantSaveIniSettings, false)) mark_dirty();
    const auto& doc = registry_.session_.document();
    // Allow ImGui to finish applying a dock drop before snapshotting and replacing the tree.
    const bool dragging = gui && (gui->IO.MouseDown[ImGuiMouseButton_Left] || !gui->DockContext.Requests.empty());
    if (!dragging && registry_.pending_operator().empty() && !doc.interacting()) {
        if (generation_ != doc.generation()) {
            generation_ = doc.generation();
            auto project = project_key(registry_.session_);
            if (project != project_) change_project(std::move(project));
        }
        if (auto request = std::exchange(request_, {})) apply(*request);
    }
    const auto* preferences = registry_.preferences().find<WorkspacePreferences>();
    if (preferences && !preferences->auto_save_) return;
    if (!save_.due(seconds, preferences ? preferences->delay_ : WorkspacePreferences{}.delay_)) return;
    try {
        flush();
    } catch (const std::exception& e) {
        base::log::warn("[workspace] Auto-save failed: {}", e.what());
        if (!std::exchange(error_reported_, true)) registry_.interaction().report_error(e.what());
    }
}

} // namespace editor
