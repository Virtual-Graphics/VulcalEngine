#include "engine/gl_context.h"
#include "render/frame/frame_manager.h"
#include "render/frame/uniform_arena.h"
#include "rhi/buffer.h"
#include "rhi/device.h"

#include <SDL3/SDL.h>
#include <cstddef>
#include <cstring>
#include <glad/glad.h>
#include <gtest/gtest.h>
#include <memory>
#include <span>
#include <stdexcept>
#include <vector>

namespace {
using vulchovy::render::FrameManager;
using vulchovy::render::UniformArena;

class FrameManagerTest : public testing::Test {
protected:
    void SetUp() override {
        engine::GLContext::prepare_attributes();
        window_ = SDL_CreateWindow("Frame manager test", 64, 64, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
        ASSERT_NE(window_, nullptr) << SDL_GetError();
        context_ = std::make_unique<engine::GLContext>(window_);
        ASSERT_EQ(glGetError(), GL_NO_ERROR);
    }

    void TearDown() override {
        if (context_) EXPECT_EQ(glGetError(), GL_NO_ERROR);
        context_.reset();
        if (window_) SDL_DestroyWindow(window_);
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }

    vulchovy::rhi::Device& device() const { return context_->device(); }

    SDL_Window* window_ = nullptr;
    std::unique_ptr<engine::GLContext> context_;
};

struct alignas(16) Block { float values[4]; };

std::span<const std::byte> bytes_of(const Block& block) { return std::as_bytes(std::span{ &block, 1 }); }

TEST_F(FrameManagerTest, UniformAllocationsAreAlignedWrittenAndSpillIntoNewChunks) {
    UniformArena arena(device());
    const auto alignment = device().limits().uniform_buffer_offset_alignment;

    const Block first{ { 1, 2, 3, 4 } };
    const auto a = arena.allocate(bytes_of(first));
    const auto b = arena.allocate(bytes_of(first));
    ASSERT_NE(a.buffer, nullptr);
    EXPECT_EQ(a.offset, 0u);
    EXPECT_EQ(b.buffer, a.buffer);
    EXPECT_EQ(b.offset % alignment, 0u);
    EXPECT_GE(b.offset, sizeof(Block));
    EXPECT_EQ(std::memcmp(a.buffer->mapped().data() + b.offset, &first, sizeof(Block)), 0);

    const std::vector<std::byte> large(UniformArena::kChunkSize);
    const auto c = arena.allocate(large);
    EXPECT_NE(c.buffer, a.buffer);
    EXPECT_EQ(c.offset, 0u);
    EXPECT_EQ(arena.chunk_count(), 2u);
    EXPECT_THROW(arena.allocate(std::vector<std::byte>(UniformArena::kChunkSize + 1)), std::invalid_argument);
    EXPECT_THROW(arena.allocate({}), std::invalid_argument);

    // reset 会复用已有的块，而不是分配新块。
    arena.reset();
    const auto d = arena.allocate(bytes_of(first));
    EXPECT_EQ(d.buffer, a.buffer);
    EXPECT_EQ(d.offset, 0u);
    EXPECT_EQ(arena.chunk_count(), 2u);
}

TEST_F(FrameManagerTest, FramesRotateSlotsAndReleaseDeferredResourcesAfterTheSlotComesBack) {
    FrameManager frames(device(), 2);
    EXPECT_FALSE(frames.in_frame());
    EXPECT_THROW(frames.current_frame(), std::logic_error);
    EXPECT_THROW(frames.end_frame(), std::logic_error);

    auto resource = std::make_shared<int>(42);
    const std::weak_ptr<int> lifetime = resource;

    auto& frame0 = frames.begin_frame();
    EXPECT_TRUE(frames.in_frame());
    EXPECT_EQ(frame0.index(), 0u);
    EXPECT_EQ(&frames.current_frame(), &frame0);
    EXPECT_THROW(frames.begin_frame(), std::logic_error);
    const auto first = frame0.allocate_uniform(bytes_of(Block{}));
    frame0.defer_release(std::move(resource));
    frames.end_frame();
    EXPECT_EQ(frames.frame_index(), 1u);

    // 第 1 帧使用另一个 slot：第 0 帧的 uniform 和延迟释放保持不变。
    auto& frame1 = frames.begin_frame();
    EXPECT_NE(&frame1, &frame0);
    EXPECT_EQ(frame1.index(), 1u);
    EXPECT_NE(frame1.allocate_uniform(bytes_of(Block{})).buffer, first.buffer);
    EXPECT_FALSE(lifetime.expired());
    frames.end_frame();

    // 第 2 帧等待 slot 0 的 fence 后复用它。
    auto& frame2 = frames.begin_frame();
    EXPECT_EQ(&frame2, &frame0);
    EXPECT_TRUE(lifetime.expired());
    const auto third = frame2.allocate_uniform(bytes_of(Block{}));
    EXPECT_EQ(third.buffer, first.buffer);
    EXPECT_EQ(third.offset, 0u);
    frames.end_frame();
}

TEST_F(FrameManagerTest, AbortedFramesStillAdvanceAndRetireTheirSlot) {
    FrameManager frames(device(), 1);
    auto resource = std::make_shared<int>(7);
    const std::weak_ptr<int> lifetime = resource;

    frames.begin_frame().defer_release(std::move(resource));
    frames.abort_frame();
    EXPECT_EQ(frames.frame_index(), 1u);
    EXPECT_FALSE(frames.in_frame());
    EXPECT_THROW(frames.abort_frame(), std::logic_error);

    frames.begin_frame();
    EXPECT_TRUE(lifetime.expired());
    frames.end_frame();
    EXPECT_THROW(FrameManager(device(), 0), std::invalid_argument);
}
} // namespace
