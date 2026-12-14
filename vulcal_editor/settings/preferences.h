#pragma once

#include "vulcal_editor/settings/settings_storage.h"
#include "vulcal_editor/settings/state_binding.h"

#include <map>
#include <typeindex>
#include <vector>

namespace editor {

class EditorRegistry;
class PreferencesPlugin;

struct PreferenceOptions {
    std::string category_;
    std::string title_;
    std::string icon_;
    std::string description_;
    unsigned version_ = 1;
    // Observe published values, including restores. Not a validator.
    std::function<void()> on_change_;
};

struct PreferenceBinding {
    using Edit = std::function<bool(vulcal::reflect::ValueRef)>;
    PreferenceOptions options_;
    StateBinding state_;
    std::function<vulcal::reflect::ValueRef()> read_;
    std::function<bool(const Edit&)> edit_;
    bool protected_ = false;

    template<typename T>
    static PreferenceBinding bind(T& value, PreferenceOptions options, std::function<void(const T&)> validate) {
        if (options.category_.empty() || options.title_.empty() || !options.version_)
            throw std::invalid_argument("Preferences need a category, title and version");
        auto state = StateBinding::bind(value, options.version_, validate);
        return {
            std::move(options), std::move(state),
            [&value]() -> vulcal::reflect::ValueRef { return std::as_const(value); },
            [&value, validate = std::move(validate)](const Edit& draw) {
                auto draft = value;
                if (!draw(draft)) return false;
                if (validate) validate(draft);
                value = std::move(draft);
                return true;
            }
        };
    }
};

// One per editor, independent of the active document or workspace. Only the
// host and the settings UI can edit; a plugin context exposes const lookup.
class Preferences {
public:
    explicit Preferences(EditorRegistry& registry) : registry_(registry) {}
    Preferences(const Preferences&) = delete;
    Preferences& operator=(const Preferences&) = delete;
    void initialize(const std::filesystem::path& root);
    void update(float seconds);
    void flush();
    bool dirty() const { return save_.dirty(); }
    bool persistent() const { return !path_.empty(); }
    bool save_failed() const { return error_reported_; }

    // Borrow for this callback only. An absent provider is not an error.
    template<typename T>
    const T* find() const {
        const auto* section = lookup(typeid(T));
        return section ? &section->binding_->read_().get<T>() : nullptr;
    }
    template<typename T>
    const T& get() const {
        if (const auto* value = find<T>()) return *value;
        throw std::out_of_range("Preference provider is not registered");
    }
    template<typename T>
    void set(const T& value) {
        const auto* section = lookup(typeid(T));
        if (!section) throw std::out_of_range("Preference provider is not registered");
        edit(*section, [&](vulcal::reflect::ValueRef draft) { draft.set(value); return true; });
    }
    void reset(std::string_view plugin);

private:
    friend class EditorRegistry;
    friend class PreferencesPlugin;
    struct Section {
        std::string_view id_;
        PreferenceBinding* binding_;
        const StateBinding::Types* types_;
    };
    const Section* lookup(std::type_index type) const;
    void restore(const Section& section);
    void capture(const Section& section);
    void edit(const Section& section, const PreferenceBinding::Edit& draw);
    void notify(const Section& section);

    EditorRegistry& registry_;
    std::vector<Section> sections_;
    std::filesystem::path path_;
    std::map<std::string, YAML::Node, std::less<>> snapshots_;
    settings::AutoSave save_;
    bool error_reported_ = false;
};

} // namespace editor
