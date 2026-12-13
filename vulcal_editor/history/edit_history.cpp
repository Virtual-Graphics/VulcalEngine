#include "vulcal_editor/history/edit_history.h"

#include <stdexcept>
#include <utility>

namespace editor {

EditHistory::EditHistory(std::size_t limit) : limit_(limit) {
    if (!limit) throw std::invalid_argument("History limit must be positive");
}

void EditHistory::require_idle() const {
    if (busy()) throw std::logic_error("Edit history is busy");
}

void EditHistory::transaction(std::string label, const std::function<void()>& edit) {
    if (replaying_) throw std::logic_error("Cannot edit during history replay");
    if (!depth_) {
        entries_.reserve(cursor_ + 1);
        pending_.label_ = std::move(label);
    }
    const auto start = pending_.records_.size();
    ++depth_;
    try {
        edit();
    } catch (...) {
        --depth_;
        replay(pending_, false, start);
        pending_.records_.resize(start);
        throw;
    }
    if (--depth_ || pending_.records_.empty()) return;

    // Only a successful nonempty commit forks the timeline. The state at the
    // left edge survives eviction, including a savepoint on that boundary.
    entries_.resize(cursor_);
    pending_.state_ = next_++;
    entries_.push_back(std::exchange(pending_, {}));
    if (entries_.size() > limit_) {
        base_ = entries_.front().state_;
        entries_.erase(entries_.begin());
    }
    cursor_ = entries_.size();
}

void EditHistory::execute(std::string label, EditRecord record) {
    transaction(std::move(label), [&] {
        if (!record.undo_ || !record.redo_) throw std::invalid_argument("Incomplete edit record");
        auto& records = pending_.records_;
        if (records.size() == records.capacity()) records.reserve(2 * records.size() + 1);
        record.redo_();
        pending_.records_.push_back(std::move(record));
    });
}

void EditHistory::record_applied(std::string label, EditRecord record) {
    if (!record.undo_ || !record.redo_) throw std::invalid_argument("Incomplete edit record");
    transaction(std::move(label), [&] { pending_.records_.push_back(std::move(record)); });
}

void EditHistory::replay(EditTransaction& entry, bool forward, std::size_t start) {
    const auto end = entry.records_.size();
    auto index = forward ? start : end;
    struct Reset {
        bool& flag_;
        ~Reset() { flag_ = false; }
    } reset{ replaying_ };
    replaying_ = true;
    try {
        if (forward) {
            for (; index < end; ++index) entry.records_[index].redo_();
        } else {
            for (; index > start; --index) entry.records_[index - 1].undo_();
        }
    } catch (...) {
        if (forward) {
            while (index > start) entry.records_[--index].undo_();
        } else {
            while (index < end) entry.records_[index++].redo_();
        }
        throw;
    }
}

std::string_view EditHistory::undo_label() const {
    return can_undo() ? std::string_view{ entries_[cursor_ - 1].label_ } : std::string_view{};
}

std::string_view EditHistory::redo_label() const {
    return can_redo() ? std::string_view{ entries_[cursor_].label_ } : std::string_view{};
}

bool EditHistory::undo() {
    if (!can_undo()) return false;
    replay(entries_[cursor_ - 1], false);
    --cursor_;
    return true;
}

bool EditHistory::redo() {
    if (!can_redo()) return false;
    replay(entries_[cursor_], true);
    ++cursor_;
    return true;
}

void EditHistory::clear() {
    require_idle();
    entries_.clear();
    cursor_ = 0;
    saved_ = base_ = next_++;
}

void EditHistory::mark_saved() {
    require_idle();
    saved_ = state();
}

} // namespace editor
