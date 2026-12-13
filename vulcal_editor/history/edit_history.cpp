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

void EditHistory::require_healthy() const {
    if (faulted_) throw std::logic_error("Edit history recovery failed. Reload the document before editing or saving.");
}

void EditHistory::rollback(std::size_t start) {
    if (faulted_) return; // An inner savepoint already failed to restore the data.
    try {
        replay(pending_, false, start);
        pending_.records_.resize(start);
    } catch (...) {
        faulted_ = true;
        pending_ = {};
        throw;
    }
}

EditDecision EditHistory::transact(std::string label, const std::function<EditDecision()>& edit) {
    require_healthy();
    if (replaying_) throw std::logic_error("Cannot edit during history replay");
    if (!depth_) {
        entries_.reserve(cursor_ + 1);
        pending_.label_ = std::move(label);
    }
    const auto start = pending_.records_.size();
    ++depth_;
    EditDecision decision;
    try {
        decision = edit();
        require_healthy(); // A caller may have caught a nested rollback failure.
    } catch (...) {
        --depth_;
        rollback(start);
        throw;
    }
    --depth_;
    if (decision == EditDecision::Cancel) rollback(start);
    if (depth_ || pending_.records_.empty()) return decision;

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
    return decision;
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

void EditHistory::resolve_applied(std::string label, std::vector<EditRecord> records, EditDecision decision) {
    require_idle();
    for (const auto& record: records) {
        if (!record.undo_ || !record.redo_) throw std::invalid_argument("Incomplete edit record");
    }
    transaction(std::move(label), [&] {
        pending_.records_ = std::move(records);
        return decision;
    });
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
        try {
            if (forward) {
                while (index > start) entry.records_[--index].undo_();
            } else {
                while (index < end) entry.records_[index++].redo_();
            }
        } catch (...) {
            faulted_ = true;
            throw;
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
    pending_ = {};
    faulted_ = false;
    cursor_ = 0;
    saved_ = base_ = next_++;
}

void EditHistory::mark_saved() {
    require_idle();
    require_healthy();
    saved_ = state();
}

} // namespace editor
