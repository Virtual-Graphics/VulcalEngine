#pragma once

#include <concepts>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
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

enum class EditDecision { Commit, Cancel };

// In particular, never convert a result-bearing callback to std::function<void()>.
template<typename F>
concept EditCallback = std::same_as<std::invoke_result_t<F&>, void> ||
                       std::same_as<std::invoke_result_t<F&>, EditDecision>;

class EditHistory {
public:
    static constexpr std::size_t default_limit = 100;
    explicit EditHistory(std::size_t limit = default_limit);
    EditHistory(const EditHistory&) = delete;
    EditHistory& operator=(const EditHistory&) = delete;

    // Nested calls are savepoints inside the outermost named transaction.
    template<EditCallback F>
    EditDecision transaction(std::string label, F&& edit) {
        return transact(std::move(label), [&] {
            if constexpr (std::same_as<std::invoke_result_t<F&>, void>) {
                std::invoke(edit);
                return EditDecision::Commit;
            } else {
                return std::invoke(edit);
            }
        });
    }
    void execute(std::string label, EditRecord record);
    void record_applied(std::string label, EditRecord record);
    // Adopt an entire preview in one step, never a partly recorded batch.
    void resolve_applied(std::string label, std::vector<EditRecord> records, EditDecision decision);
    bool busy() const { return depth_ || replaying_; }
    // Failed rollback/compensation makes the timeline unusable until the
    // caller replaces the data and establishes a new baseline with clear().
    bool faulted() const { return faulted_; }
    void require_healthy() const;
    bool can_undo() const { return !faulted_ && !busy() && cursor_ > 0; }
    bool can_redo() const { return !faulted_ && !busy() && cursor_ < entries_.size(); }
    std::string_view undo_label() const;
    std::string_view redo_label() const;
    bool undo();
    bool redo();
    void clear();
    void mark_saved();
    bool dirty() const { return faulted_ || state() != saved_ || !pending_.records_.empty(); }

private:
    EditDecision transact(std::string label, const std::function<EditDecision()>& edit);
    void rollback(std::size_t start);
    void require_idle() const;
    void replay(EditTransaction& entry, bool forward, std::size_t start = 0);
    std::uint64_t state() const { return cursor_ ? entries_[cursor_ - 1].state_ : base_; }

    const std::size_t limit_;
    std::vector<EditTransaction> entries_;
    EditTransaction pending_;
    std::size_t cursor_ = 0;
    std::size_t depth_ = 0;
    bool replaying_ = false;
    bool faulted_ = false;
    std::uint64_t base_ = 0;
    std::uint64_t saved_ = 0;
    std::uint64_t next_ = 1;
};

} // namespace editor
