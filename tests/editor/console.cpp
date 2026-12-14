#include "vulcal_editor/plugins/console_log.h"

#include <gtest/gtest.h>
#include <spdlog/logger.h>

namespace {
using namespace editor;

struct ConsoleCapture : testing::Test {
    std::shared_ptr<ConsoleLog> log = std::make_shared<ConsoleLog>();
    spdlog::logger source{ "test", log };
    ConsoleState state;
    void SetUp() override { source.set_level(spdlog::level::trace); }
};

TEST_F(ConsoleCapture, FiltersChannelsAndMultilineTextWithoutChangingTheLogger) {
    source.trace("tracing");
    source.debug("debugging");
    source.info("Loading textures");
    source.warn("[render] Missing Texture");
    source.error("[script] failed\n  near texture.lua:12");
    source.critical("critical");
    ASSERT_EQ(log->visible(state).size(), 4);
    EXPECT_EQ(log->count(ConsoleGroup::Debug), 2);
    EXPECT_EQ(log->count(ConsoleGroup::Error), 2);
    EXPECT_EQ(log->visible(state).front()->time_.size(), 12);
    state.search_ = "TEXTURE";
    state.warnings_ = false;
    state.timestamps_ = false;
    EXPECT_EQ(log->copy_text(state), "[info] Loading textures\n[error] [script] failed\n  near texture.lua:12");
    source.info("Another Texture");
    ASSERT_EQ(log->visible(state).size(), 3);
    state = {};
    state.debug_ = true;
    EXPECT_EQ(log->visible(state).size(), 7);
    EXPECT_EQ(source.level(), spdlog::level::trace);
}

TEST_F(ConsoleCapture, EvictsVisibleAndHiddenEntriesAndResetsCountersOnClear) {
    source.info("old");
    source.debug("hidden");
    for (std::size_t i = 0; i < ConsoleLog::capacity; ++i) source.warn("message {}", i);
    ASSERT_EQ(log->visible(state).size(), ConsoleLog::capacity);
    EXPECT_EQ(log->visible(state).front()->message_, "message 0");
    EXPECT_EQ(log->count(ConsoleGroup::Warning), ConsoleLog::capacity);
    EXPECT_EQ(log->count(ConsoleGroup::Debug), 0);
    EXPECT_EQ(log->count(ConsoleGroup::Info), 0);
    const auto last = log->visible(state).back()->id_;
    log->clear();
    EXPECT_TRUE(log->empty());
    EXPECT_TRUE(log->visible(state).empty());
    EXPECT_EQ(log->count(ConsoleGroup::Warning), 0);
    source.info("fresh");
    EXPECT_GT(log->visible(state).front()->id_, last);
}

TEST_F(ConsoleCapture, OwnsBoundedMessagesWithoutSplittingUtf8OrTruncatingAtNul) {
    std::string prefix(ConsoleLog::message_limit - 4, 'x');
    source.info("{}", prefix + "测试");
    source.info("{}", std::string("abc\0def", 7));
    ASSERT_EQ(log->visible(state).size(), 2);
    EXPECT_EQ(log->visible(state).front()->message_, prefix + "...");
    EXPECT_EQ(log->visible(state).back()->message_, "abc def");
}

} // namespace
