#include "vulcal_editor/history/edit_history.h"

#include <gtest/gtest.h>

#include <stdexcept>

namespace {

using editor::EditHistory;
using editor::EditRecord;
using editor::EditDecision;

static_assert(!editor::EditCallback<decltype([] { return false; })>);

EditRecord append(std::string& text, char ch) {
    return { [&text] { text.pop_back(); }, [&text, ch] { text += ch; } };
}

TEST(EditHistory, NestedSavepointsUndoInReverseAndRedoInOrder) {
    std::string text;
    EditHistory history;
    history.transaction("Word", [&] {
        history.execute("A", append(text, 'A'));
        EXPECT_TRUE(history.dirty());
        EXPECT_THROW(history.mark_saved(), std::logic_error);
        EXPECT_THROW(history.transaction("Discard", [&] {
            history.execute("X", append(text, 'X'));
            throw std::runtime_error("failed");
        }), std::runtime_error);
        EXPECT_EQ(text, "A");
        history.execute("B", append(text, 'B'));
    });
    EXPECT_EQ(history.undo_label(), "Word");
    EXPECT_TRUE(history.undo());
    EXPECT_FALSE(history.dirty());
    EXPECT_TRUE(text.empty());
    EXPECT_EQ(history.redo_label(), "Word");
    EXPECT_TRUE(history.redo());
    EXPECT_EQ(text, "AB");
    EXPECT_FALSE(history.redo());
}

TEST(EditHistory, FailedAndEmptyTransactionsPreserveSavedRedoBranch) {
    std::string text;
    EditHistory history;
    history.execute("A", append(text, 'A'));
    history.mark_saved();
    history.undo();
    history.transaction("Empty", [] {});
    EXPECT_THROW(history.transaction("Fail", [&] {
        history.execute("B", append(text, 'B'));
        throw std::runtime_error("failed");
    }), std::runtime_error);
    EXPECT_TRUE(text.empty());
    EXPECT_TRUE(history.redo());
    EXPECT_FALSE(history.dirty());
    history.undo();
    text = "B";
    history.record_applied("B", append(text, 'B'));
    EXPECT_TRUE(history.dirty());
    EXPECT_FALSE(history.can_redo());
    history.clear();
    EXPECT_FALSE(history.dirty());
    EXPECT_FALSE(history.can_undo());
}

TEST(EditHistory, EvictionRetainsTheIdentityOfTheOldestReachableState) {
    std::string text;
    EditHistory history{ 2 };
    history.execute("A", append(text, 'A'));
    history.mark_saved();
    history.execute("B", append(text, 'B'));
    history.execute("C", append(text, 'C'));
    history.undo();
    history.undo();
    EXPECT_FALSE(history.undo());
    EXPECT_FALSE(history.dirty());
    EXPECT_EQ(text, "A");
}

TEST(EditHistory, FailedReplayCompensatesCompletedRecordsAndKeepsCursor) {
    std::string text;
    EditHistory history;
    bool fail = false;
    history.transaction("Word", [&] {
        history.execute("A", { [&] {
            if (fail) throw std::runtime_error("failed");
            text.pop_back();
        }, [&] { text += 'A'; } });
        history.execute("B", append(text, 'B'));
    });
    fail = true;
    EXPECT_THROW(history.undo(), std::runtime_error);
    EXPECT_EQ(text, "AB");
    EXPECT_TRUE(history.can_undo());
    fail = false;
    EXPECT_TRUE(history.undo());
    EXPECT_TRUE(text.empty());
}

TEST(EditHistory, ExplicitCancelRestoresOnlyTheCurrentSavepointAndPreservesRedo) {
    EditHistory history;
    std::string text;
    history.transaction("Word", [&] {
        history.execute("A", append(text, 'A'));
        EXPECT_EQ(history.transaction("Discard", [&] {
            history.execute("X", append(text, 'X'));
            return EditDecision::Cancel;
        }), EditDecision::Cancel);
        EXPECT_EQ(text, "A");
        history.execute("B", append(text, 'B'));
        return EditDecision::Commit;
    });
    history.mark_saved();
    ASSERT_TRUE(history.undo());
    EXPECT_EQ(history.transaction("Cancelled", [&] {
        history.execute("X", append(text, 'X'));
        return EditDecision::Cancel;
    }), EditDecision::Cancel);
    EXPECT_TRUE(text.empty());
    EXPECT_TRUE(history.redo());
    EXPECT_EQ(text, "AB");
    EXPECT_FALSE(history.dirty());
}

TEST(EditHistory, FailedRollbackCannotLeakIntoAnotherTransactionEvenIfCaught) {
    EditHistory history;
    std::string text;
    EXPECT_THROW(history.transaction("Outer", [&] {
        history.execute("A", append(text, 'A'));
        EXPECT_THROW(history.transaction("Inner", [&] {
            history.execute("B", { [] { throw std::runtime_error("restore failed"); }, [&] { text += 'B'; } });
            throw std::runtime_error("edit failed");
        }), std::runtime_error);
    }), std::logic_error);
    EXPECT_TRUE(history.faulted());
    EXPECT_TRUE(history.dirty());
    EXPECT_FALSE(history.busy());
    EXPECT_FALSE(history.undo());
    EXPECT_FALSE(history.redo());
    EXPECT_THROW(history.mark_saved(), std::logic_error);
    EXPECT_THROW(history.execute("C", append(text, 'C')), std::logic_error);
    EXPECT_EQ(text, "AB");
    text.clear();
    history.clear();
    history.execute("D", append(text, 'D'));
    EXPECT_TRUE(history.undo());
    EXPECT_TRUE(text.empty());
    EXPECT_FALSE(history.dirty());
}

TEST(EditHistory, FailedCompensationQuarantinesEvenASavedTimeline) {
    EditHistory history;
    bool fail = false;
    const auto conditional = [&] { if (fail) throw std::runtime_error("restore failed"); };
    history.transaction("Group", [&] {
        history.execute("A", { conditional, [] {} });
        history.execute("B", { [] {}, conditional });
    });
    history.mark_saved();
    fail = true;
    EXPECT_THROW(history.undo(), std::runtime_error);
    EXPECT_TRUE(history.faulted());
    EXPECT_TRUE(history.dirty());
    EXPECT_FALSE(history.can_undo());
    EXPECT_FALSE(history.can_redo());
}

} // namespace
