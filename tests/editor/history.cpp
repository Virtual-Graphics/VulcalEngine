#include "vulcal_editor/history/edit_history.h"

#include <gtest/gtest.h>

#include <stdexcept>

namespace {

using editor::EditHistory;
using editor::EditRecord;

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

} // namespace
