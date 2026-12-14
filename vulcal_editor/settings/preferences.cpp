#include "vulcal_editor/settings/preferences.h"
#include "vulcal_editor/core/editor_registry.h"
#include "base/logger.h"

#include <algorithm>

namespace editor {

const Preferences::Section* Preferences::lookup(std::type_index type) const {
    for (const auto& section: sections_) if (section.binding_->read_().type() == type) return &section;
    return nullptr;
}

void Preferences::notify(const Section& section) {
    const auto& changed = section.binding_->options_.on_change_;
    if (changed) registry_.interaction().run_guarded(changed);
}

void Preferences::restore(const Section& section) {
    auto& binding = *section.binding_;
    const auto it = snapshots_.find(section.id_);
    binding.protected_ = false;
    try {
        binding.state_.restore_(*section.types_, it == snapshots_.end() ? nullptr : &it->second);
    } catch (const std::exception& error) {
        // Never replace a newer or broken section when another plugin saves.
        binding.protected_ = true;
        binding.state_.restore_(*section.types_, nullptr);
        const auto message = "Preferences for " + std::string(section.id_) + ": " + error.what() +
            ". Using defaults. Reset this section to replace its saved data.";
        base::log::warn("[preferences] {}", message);
        registry_.interaction().report_error(message);
    }
    notify(section);
}

void Preferences::capture(const Section& section) {
    if (section.binding_->protected_) return;
    auto snapshot = section.binding_->state_.capture_(*section.types_);
    // YAML::Node assignment may mutate a shared node. Replace the map entry instead.
    const std::string key(section.id_);
    snapshots_.erase(key);
    snapshots_.emplace(key, std::move(snapshot));
}

void Preferences::edit(const Section& section, const PreferenceBinding::Edit& draw) {
    EditorRegistry::DispatchScope guard(registry_.dispatch_depth_);
    if (section.binding_->protected_) throw std::logic_error("Reset incompatible preferences before editing");
    if (!section.binding_->edit_(draw)) return;
    save_.mark_dirty();
    notify(section);
}

void Preferences::reset(std::string_view plugin) {
    EditorRegistry::DispatchScope guard(registry_.dispatch_depth_);
    const auto it = std::ranges::find(sections_, plugin, &Section::id_);
    if (it == sections_.end()) throw std::out_of_range("Unknown preference section");
    it->binding_->state_.restore_(*it->types_, nullptr);
    it->binding_->protected_ = false;
    save_.mark_dirty();
    notify(*it);
}

void Preferences::initialize(const std::filesystem::path& root) {
    registry_.require_idle();
    if (root.empty()) return;
    const auto path = root / "preferences.yaml";
    decltype(snapshots_) loaded;
    if (std::filesystem::exists(path)) {
        const auto doc = YAML::Load(settings::read(path));
        if (doc["version"].as<unsigned>() != 1 || !doc["plugins"].IsMap())
            throw std::runtime_error("Invalid editor preferences");
        for (const auto& item: doc["plugins"]) {
            if (!loaded.emplace(item.first.as<std::string>(), item.second).second)
                throw std::runtime_error("Duplicate preference section");
        }
    }
    EditorRegistry::DispatchScope guard(registry_.dispatch_depth_);
    snapshots_ = std::move(loaded);
    for (const auto& section: sections_) restore(section);
    // Do not enable writes to a file we could not read.
    path_ = path;
}

void Preferences::flush() {
    registry_.require_idle();
    if (!dirty()) return;
    EditorRegistry::DispatchScope guard(registry_.dispatch_depth_);
    try {
        for (const auto& section: sections_) capture(section);
        if (persistent()) {
            YAML::Node doc;
            doc["version"] = 1;
            doc["plugins"] = YAML::Node(YAML::NodeType::Map);
            for (const auto& [id, snapshot]: snapshots_) doc["plugins"][id] = snapshot;
            settings::write_atomic(path_, YAML::Dump(doc));
        }
        save_.saved();
        error_reported_ = false;
    } catch (...) {
        save_.failed();
        throw;
    }
}

void Preferences::update(float seconds) {
    if (!save_.due(seconds)) return;
    try {
        flush();
    } catch (const std::exception& error) {
        base::log::warn("[preferences] Auto-save failed: {}", error.what());
        if (!std::exchange(error_reported_, true)) registry_.interaction().report_error(error.what());
    }
}

} // namespace editor
