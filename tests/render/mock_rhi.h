#pragma once

#include "rhi/device.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <stdexcept>
#include <utility>
#include <variant>
#include <vector>

namespace vulchovy::test {

class MockDevice;

class MockImage final : public rhi::Image {
public:
    MockImage(const rhi::Device& device, rhi::ImageDesc desc, std::uint32_t id)
        : device_(device), desc_(std::move(desc)), id_(id) {}

    const rhi::ImageDesc& desc() const noexcept override { return desc_; }
    const rhi::Device&    device() const noexcept override { return device_; }
    std::uint32_t         id() const noexcept { return id_; }

private:
    const rhi::Device& device_;
    rhi::ImageDesc     desc_;
    std::uint32_t      id_ = 0;
};

class MockImageView final : public rhi::ImageView {
public:
    MockImageView(std::shared_ptr<rhi::Image> image, rhi::ImageViewDesc desc)
        : image_(std::move(image)), desc_(std::move(desc)) {}

    const rhi::ImageViewDesc&   desc() const noexcept override { return desc_; }
    const rhi::Image&           image() const noexcept override { return *image_; }
    std::shared_ptr<rhi::Image> image_ptr() const noexcept override { return image_; }
    const rhi::Device&          device() const noexcept override { return image_->device(); }

private:
    std::shared_ptr<rhi::Image> image_;
    rhi::ImageViewDesc          desc_;
};

class MockBuffer final : public rhi::Buffer {
public:
    MockBuffer(const rhi::Device& device, rhi::BufferDesc desc, std::uint32_t id)
        : device_(device), desc_(desc), id_(id) {
        if (desc.memory == rhi::BufferMemory::HostVisible) {
            storage_.resize(desc.size_bytes);
        }
    }

    const rhi::BufferDesc& desc() const noexcept override { return desc_; }
    const rhi::Device&     device() const noexcept override { return device_; }
    std::span<std::byte>   mapped() noexcept override { return storage_; }
    std::uint32_t          id() const noexcept { return id_; }

private:
    const rhi::Device&     device_;
    rhi::BufferDesc        desc_;
    std::uint32_t          id_ = 0;
    std::vector<std::byte> storage_;
};

class MockFence final : public rhi::Fence {
public:
    explicit MockFence(const rhi::Device& device) : device_(device) {}
    const rhi::Device& device() const noexcept override { return device_; }

private:
    const rhi::Device& device_;
};

class MockSampler final : public rhi::Sampler {
public:
    MockSampler(const rhi::Device& device, rhi::SamplerDesc desc)
        : device_(device), desc_(desc) {}

    const rhi::SamplerDesc& desc() const noexcept override { return desc_; }
    const rhi::Device&      device() const noexcept override { return device_; }

private:
    const rhi::Device& device_;
    rhi::SamplerDesc   desc_;
};

class MockPipeline final : public rhi::GraphicsPipeline {
public:
    explicit MockPipeline(rhi::GraphicsPipelineDesc desc) : desc_(std::move(desc)) {}
    const rhi::GraphicsPipelineDesc& desc() const noexcept override { return desc_; }

private:
    rhi::GraphicsPipelineDesc desc_;
};

class MockComputePipeline final : public rhi::ComputePipeline {
public:
    explicit MockComputePipeline(rhi::ComputePipelineDesc desc) : desc_(std::move(desc)) {}
    const rhi::ComputePipelineDesc& desc() const noexcept override { return desc_; }

private:
    rhi::ComputePipelineDesc desc_;
};

struct RecordedBarrier {
    std::vector<rhi::ImageBarrier>  images;
    std::vector<rhi::BufferBarrier> buffers;
};

struct RecordedBeginRendering {
    rhi::RenderingInfo info;
};

struct RecordedEndRendering {};

using RecordedCommand = std::variant<RecordedBarrier, RecordedBeginRendering, RecordedEndRendering>;

class MockCommandBuffer final : public rhi::CommandBuffer {
public:
    void begin() override { recording_ = true; }

    void pipeline_barrier(const rhi::BarrierBatch& barriers) override {
        if (!recording_) throw std::logic_error("pipeline_barrier outside recording");
        if (in_rendering_) throw std::logic_error("pipeline_barrier inside rendering");
        RecordedBarrier rec;
        rec.images.assign(barriers.images.begin(), barriers.images.end());
        rec.buffers.assign(barriers.buffers.begin(), barriers.buffers.end());
        commands.push_back(std::move(rec));
    }

    void copy_image_to_buffer(const rhi::Image&, rhi::Buffer&, const rhi::ImageBufferCopyRegion&) override {
        if (!recording_) throw std::logic_error("copy_image_to_buffer outside recording");
        if (in_rendering_) throw std::logic_error("copy_image_to_buffer inside rendering");
    }

    void generate_mipmaps(rhi::Image&) override {
        if (!recording_) throw std::logic_error("generate_mipmaps outside recording");
        if (in_rendering_) throw std::logic_error("generate_mipmaps inside rendering");
    }

    void begin_rendering(rhi::RenderingInfo info) override {
        if (!recording_ || in_rendering_) throw std::logic_error("invalid begin_rendering");
        in_rendering_ = true;
        commands.push_back(RecordedBeginRendering{ std::move(info) });
    }

    void end_rendering() override {
        if (!in_rendering_) throw std::logic_error("invalid end_rendering");
        in_rendering_ = false;
        commands.push_back(RecordedEndRendering{});
    }

    void end() override {
        if (!recording_ || in_rendering_) throw std::logic_error("invalid end");
        recording_ = false;
    }

    void bind_pipeline(rhi::GraphicsPipeline&) override {}
    void bind_compute_pipeline(rhi::ComputePipeline&) override {}
    void set_scissor(std::int32_t, std::int32_t, std::uint32_t, std::uint32_t) override {}
    void bind_uniform_buffer(std::uint32_t, rhi::Buffer&, std::size_t, std::size_t) override {}
    void update_buffer(rhi::Buffer&, std::span<const std::byte>, std::size_t) override {}
    void bind_sampled_image(std::uint32_t, const rhi::ImageView&, const rhi::Sampler&) override {}
    void bind_storage_image(std::uint32_t, const rhi::ImageView&) override {}
    void bind_vertex_buffer(std::uint32_t, std::shared_ptr<rhi::Buffer>, std::size_t) override {}
    void bind_index_buffer(std::shared_ptr<rhi::Buffer>, rhi::IndexType, std::size_t) override {}
    void draw(std::uint32_t, std::uint32_t = 0) override {}
    void draw_indexed(std::uint32_t, std::uint32_t, std::int32_t) override {}
    void dispatch(std::uint32_t, std::uint32_t, std::uint32_t) override {}

    void reset_log() { commands.clear(); }

    std::vector<RecordedCommand> commands;

private:
    bool recording_    = false;
    bool in_rendering_ = false;
};

class MockDevice final : public rhi::Device {
public:
    MockDevice() {
        limits_.max_texture_size              = 8192;
        limits_.max_render_target_width       = 8192;
        limits_.max_render_target_height      = 8192;
        limits_.max_vertex_bindings           = 16;
        limits_.max_vertex_attributes         = 16;
        limits_.max_vertex_stride             = 2048;
        limits_.max_vertex_attribute_offset   = 2048;
        limits_.uniform_buffer_offset_alignment = 256;
    }

    const rhi::DeviceLimits& limits() const override { return limits_; }

    std::unique_ptr<rhi::CommandBuffer> create_command_buffer() override {
        return std::make_unique<MockCommandBuffer>();
    }

    void submit(rhi::CommandBuffer&, rhi::Fence*) override {}
    std::unique_ptr<rhi::Fence> create_fence() override { return std::make_unique<MockFence>(*this); }
    void wait(rhi::Fence&) override {}

    std::shared_ptr<rhi::GraphicsPipeline> create_graphics_pipeline(const rhi::GraphicsPipelineDesc& desc) override {
        return std::make_shared<MockPipeline>(desc);
    }

    std::shared_ptr<rhi::ComputePipeline> create_compute_pipeline(const rhi::ComputePipelineDesc& desc) override {
        return std::make_shared<MockComputePipeline>(desc);
    }

    std::shared_ptr<rhi::Buffer> create_buffer(const rhi::BufferDesc& desc) override {
        ++buffers_created;
        return std::make_shared<MockBuffer>(*this, desc, ++next_id_);
    }

    void upload_buffer(rhi::Buffer&, std::span<const std::byte>, std::size_t) override {}

    bool supports_image(const rhi::ImageDesc&) const override { return true; }

    std::shared_ptr<rhi::Image> create_image(const rhi::ImageDesc& desc) override {
        ++images_created;
        return std::make_shared<MockImage>(*this, desc, ++next_id_);
    }

    std::shared_ptr<rhi::ImageView> create_image_view(std::shared_ptr<rhi::Image> image,
                                                      const rhi::ImageViewDesc& desc) override {
        ++views_created;
        return std::make_shared<MockImageView>(std::move(image), desc);
    }

    std::shared_ptr<rhi::Sampler> create_sampler(const rhi::SamplerDesc& desc) override {
        return std::make_shared<MockSampler>(*this, desc);
    }

    void upload_image(rhi::Image&, const rhi::ImageUpload&) override {}
    void generate_mipmaps(rhi::Image&) override {}

    std::size_t images_created  = 0;
    std::size_t views_created   = 0;
    std::size_t buffers_created = 0;

private:
    rhi::DeviceLimits limits_;
    std::uint32_t     next_id_ = 0;
};

} // namespace vulchovy::test
