#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace editor {

// Each operation owns its data. A callback that throws must leave its own
// target unchanged; the history compensates the other completed operations.
struct EditRecord {
    std::function<void()> undo_;
    std::function<void()> redo_;
};

struct EditTransaction {
    std::string label_;
    std::vector<EditRecord> records_;
    std::uint64_t state_ = 0;
};

class EditHistory {
public:
    static constexpr std::size_t default_limit = 100;
    explicit EditHistory(std::size_t limit = default_limit);
    EditHistory(const EditHistory&) = delete;
    EditHistory& operator=(const EditHistory&) = delete;

    // Nested calls are savepoints inside the outermost named transaction.
    void transaction(std::string label, const std::function<void()>& edit);
    void execute(std::string label, EditRecord record);
    void record_applied(std::string label, EditRecord record);
    bool busy() const { return depth_ || replaying_; }
    bool can_undo() const { return !busy() && cursor_ > 0; }
    bool can_redo() const { return !busy() && cursor_ < entries_.size(); }
    std::string_view undo_label() const;
    std::string_view redo_label() const;
    bool undo();
    bool redo();
    void clear();
    void mark_saved();
    bool dirty() const { return state() != saved_ || !pending_.records_.empty(); }

private:
    void require_idle() const;
    void replay(EditTransaction& entry, bool forward, std::size_t start = 0);
    std::uint64_t state() const { return cursor_ ? entries_[cursor_ - 1].state_ : base_; }

    const std::size_t limit_;
    std::vector<EditTransaction> entries_;
    EditTransaction pending_;
    std::size_t cursor_ = 0;
    std::size_t depth_ = 0;
    bool replaying_ = false;
    std::uint64_t base_ = 0;
    std::uint64_t saved_ = 0;
    std::uint64_t next_ = 1;
};

} // namespace editor
