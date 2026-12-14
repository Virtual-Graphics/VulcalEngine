#include "vulcal_editor/services/scene_document.h"

#include "base/logger.h"

#include <algorithm>
#include <vector>

namespace editor {
using namespace vulcal::scene;

struct ScenePreview {
    struct Change {
        base::UUID id_;
        std::string key_;
        ComponentSnapshot::Ptr before_, after_;
    };

    SceneDocument& document_;
    std::string label_;
    std::string source_; // Nonempty only for a frame-driven widget.
    std::string owner_;
    EditDecision on_unload_;
    std::vector<std::string> contributors_;
    std::vector<Change> changes_;
    bool touched_ = false;
};

bool SceneDocument::continues_gesture(Entity entity, const Binding& binding, const EditInteraction& gesture) const {
    if (!preview_ || preview_->source_.empty() || preview_->source_ != gesture.source_ ||
        preview_->owner_ != gesture.owner_ || preview_->changes_.empty()) return false;
    const auto& target = preview_->changes_.front();
    return target.id_ == entity.get_component<IDComponent>().id_ && target.key_ == binding.key_;
}

SceneInteraction& SceneInteraction::operator=(SceneInteraction&& other) noexcept {
    if (this == &other) return *this;
    SceneInteraction previous(std::move(*this));
    preview_ = std::move(other.preview_);
    return *this;
}

SceneInteraction::~SceneInteraction() {
    try {
        cancel();
    } catch (...) {
        // Failed snapshot rollback is quarantined by EditHistory, including on unwinding.
        base::log::error("[editor] Failed to cancel abandoned tool interaction");
    }
}

SceneDocument& SceneInteraction::document() const {
    const auto preview = preview_.lock();
    if (!preview) throw std::logic_error("This scene interaction has ended");
    return preview->document_;
}

void SceneInteraction::commit() {
    if (active()) document().finish_interaction();
}

void SceneInteraction::cancel() {
    if (active()) document().cancel_interaction();
}

void SceneInteraction::set_value(Entity entity, vulcal::reflect::ValueRef value) {
    auto& doc = document();
    try {
        doc.require_edit_entity(entity);
        const auto& binding = value.type() == typeid(TagComponent) ? doc.schema_.name_binding() : doc.schema_.binding(value.type());
        doc.update_preview(entity, binding, binding.capture(value));
    } catch (...) {
        cancel();
        throw;
    }
}

void SceneInteraction::edit_component(Entity entity, const ComponentBinding& type, const ComponentBinding::Edit& edit) {
    auto& doc = document();
    try {
        doc.require_edit_entity(entity);
        const auto& binding = doc.registered(type);
        auto draft = binding.draft(entity, edit);
        document().update_preview(entity, binding, std::move(draft));
    } catch (...) {
        cancel();
        throw;
    }
}

bool SceneDocument::scene_dirty() const {
    return history_.dirty() || (preview_ && std::ranges::any_of(preview_->changes_, [](const auto& change) {
        return change.after_ != nullptr;
    }));
}

SceneInteraction SceneDocument::begin_interaction(std::string label, std::string_view owner, EditDecision on_unload) {
    require_idle();
    history_.require_healthy();
    if (label.empty() || !project_manager_.has_scene()) throw std::logic_error("A scene interaction needs a scene and a label");
    finish_interaction();
    preview_ = std::make_shared<ScenePreview>(*this, std::move(label), std::string{}, std::string(owner), on_unload);
    return SceneInteraction(preview_);
}

void SceneDocument::update_preview(Entity entity, const Binding& binding, Snapshot after) {
    auto& preview = *preview_;
    preview.touched_ = true;
    if (!after || after->matches(entity)) return;
    const auto id = entity.get_component<IDComponent>().id_;
    auto& changes = preview.changes_;
    auto it = std::ranges::find_if(changes, [&](const auto& c) { return c.id_ == id && c.key_ == binding.key_; });
    if (it == changes.end()) {
        changes.push_back({ id, binding.key_, binding.capture(binding.get_(entity)), {} });
        it = std::prev(changes.end());
    }
    after->restore(entity);
    it->after_ = std::move(after);
    mark_scene_changed();
    // Keep the origin even if a drag passes through it on the way back.
    if (it->before_->matches(entity)) it->after_.reset();
}

void SceneDocument::apply_edit(Entity entity, const Binding& binding, Snapshot after, const EditInteraction& interaction) {
    if (!after && !preview_) return;
    const bool continuing = continues_gesture(entity, binding, interaction);
    if (interaction.cancelled_) {
        if (continuing) cancel_interaction();
        return;
    }
    if (!continuing) {
        if (!after || after->matches(entity)) return;
        if (interaction.active_ && (history_.busy() || interaction.source_.empty()))
            throw std::logic_error("Invalid continuous edit");
        finish_interaction();
        auto label = !interaction.label_.empty() ? std::string(interaction.label_)
                : binding.type_ == typeid(TagComponent) ? "Rename Entity" : "Edit " + component_name(binding);
        if (!interaction.active_) {
            const auto id = entity.get_component<IDComponent>().id_;
            auto before = binding.capture(binding.get_(entity));
            history_.execute(std::move(label), component_record(id, binding.key_, before, after));
            return;
        }
        auto preview = std::make_shared<ScenePreview>(*this, std::move(label), std::string(interaction.source_),
                                                       std::string(interaction.owner_), interaction.on_unload_);
        for (auto contributor: interaction.contributors_) preview->contributors_.emplace_back(contributor);
        preview_ = std::move(preview);
    }
    try {
        update_preview(entity, binding, std::move(after));
    } catch (...) {
        cancel_interaction();
        throw;
    }
    if (!interaction.active_) finish_interaction();
}

void SceneDocument::resolve_interaction(EditDecision decision) {
    if (!preview_) return;
    std::vector<EditRecord> records;
    for (const auto& c: preview_->changes_) {
        if (c.after_) records.push_back(component_record(c.id_, c.key_, c.before_, c.after_));
    }
    try {
        if (!records.empty()) history_.resolve_applied(preview_->label_, std::move(records), decision);
    } catch (...) {
        if (history_.faulted()) preview_.reset();
        throw;
    }
    preview_.reset();
}

void SceneDocument::release_interaction(std::string_view owner) {
    if (!preview_ || owner.empty()) return;
    if (preview_->owner_ == owner || std::ranges::contains(preview_->contributors_, owner)) {
        resolve_interaction(preview_->on_unload_);
    }
}

void SceneDocument::finish_interaction() { resolve_interaction(EditDecision::Commit); }
void SceneDocument::cancel_interaction() { resolve_interaction(EditDecision::Cancel); }

void SceneDocument::end_edit_frame() {
    // A hidden widget stops reporting; explicit tools may legitimately wait for input.
    if (preview_ && !preview_->source_.empty() && !std::exchange(preview_->touched_, false)) finish_interaction();
}

} // namespace editor
