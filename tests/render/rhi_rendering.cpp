#include "engine/gl_context.h"
#include "render/renderer.h"
#include "rhi/device.h"
#include "rhi/opengl/image_view.h"

#include <SDL3/SDL.h>
#include <array>
#include <cstdint>
#include <cstring>
#include <glad/glad.h>
#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>

namespace {
namespace render = vulchovy::render;
using namespace vulchovy::rhi;
using Pixel = std::array<std::uint8_t, 4>;

class RHIRenderingTest : public testing::Test {
protected:
    void SetUp() override {
        engine::GLContext::prepare_attributes();
        window_ = SDL_CreateWindow("RHI rendering test", 128, 128, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
        ASSERT_NE(window_, nullptr) << SDL_GetError();
        context_  = std::make_unique<engine::GLContext>(window_);
        renderer_ = std::make_unique<render::Renderer>(context_->device());
        target_.emplace(context_->device(), render::RenderTarget::Spec{ .width = 128, .height = 128 });
        ASSERT_EQ(glGetError(), GL_NO_ERROR);
    }

    void TearDown() override {
        if (context_) EXPECT_EQ(glGetError(), GL_NO_ERROR);
        target_.reset();
        renderer_.reset();
        context_.reset();
        if (window_) SDL_DestroyWindow(window_);
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }

    Pixel pixel(int x, int y) const {
        Pixel value{};
        const GLuint texture = gl::require_opengl_image_view(*target_->attachments().color).native_texture();
        glGetTextureSubImage(texture, 0, x, y, 0, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, 4, value.data());
        return value;
    }

    // 每次调用都是一个完整的宿主帧，测试可以紧接着读回像素。
    template<class... Args>
    void render_frame(const Args&... args) {
        renderer_->begin_frame();
        try {
            renderer_->render(args...);
        } catch (...) {
            renderer_->abort_frame();
            throw;
        }
        renderer_->end_frame();
    }

    static render::MeshData quad() {
        render::MeshData mesh;
        mesh.vertices_ = {
            { { -1, -1, 0 }, { 0, 0, 1 }, { 0, 0 }, { 1, 0, 0, 1 } },
            { {  1, -1, 0 }, { 0, 0, 1 }, { 1, 0 }, { 1, 0, 0, 1 } },
            { {  1,  1, 0 }, { 0, 0, 1 }, { 1, 1 }, { 1, 0, 0, 1 } },
            { { -1,  1, 0 }, { 0, 0, 1 }, { 0, 1 }, { 1, 0, 0, 1 } },
        };
        mesh.indices_ = { 0, 1, 2, 2, 3, 0 };
        return mesh;
    }

    SDL_Window* window_ = nullptr;
    std::unique_ptr<engine::GLContext> context_;
    std::unique_ptr<render::Renderer> renderer_;
    std::optional<render::RenderTarget> target_;
};

TEST_F(RHIRenderingTest, WindowRenderingUsesExplicitFramebufferSize) {
    int width = 0;
    int height = 0;
    ASSERT_TRUE(SDL_GetWindowSizeInPixels(window_, &width, &height));
    ASSERT_GT(width, 8);
    ASSERT_GT(height, 8);

    render::RenderData data;
    data.environment_.ambient_color_ = { 1, 1, 1 };
    data.environment_.clear_color_ = { 0, 0, 1, 1 };
    data.meshes_.push_back({
        .mesh_            = renderer_->create_mesh(quad()),
        .materials_       = { renderer_->create_material({ .base_color_factor_ = { 1, 0, 0, 1 } }) },
        .world_transform_ = glm::scale(glm::mat4{ 1 }, { 0.5f, 0.5f, 1.0f }),
    });

    glViewport(0, 0, 1, 1);
    render_frame(data, static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height));

    Pixel value{};
    glReadPixels(width / 2, height / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, value.data());
    EXPECT_EQ(value, (Pixel{ 255, 0, 0, 255 }));
    glReadPixels(2, 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, value.data());
    EXPECT_EQ(value, (Pixel{ 0, 0, 255, 255 }));
}

TEST_F(RHIRenderingTest, IndexedDrawUsesBufferOffsetsAndRetainsRecordedBuffers) {
    auto& device = context_->device();
    const glm::vec2 positions[]{
        { -0.75f, -0.75f }, { -0.75f, -0.75f },
        { -0.75f, -0.75f }, { 0.75f, -0.75f }, { 0.0f, 0.75f },
    };
    const std::uint16_t indices[]{ 0, 0, 0, 0, 1, 2 };
    auto vertices = device.create_buffer({ .size_bytes = sizeof(positions), .usage = BufferUsage::Vertex });
    auto elements = device.create_buffer({ .size_bytes = sizeof(indices), .usage = BufferUsage::Index });
    device.upload_buffer(*vertices, std::as_bytes(std::span{ positions }));
    EXPECT_THROW(device.upload_buffer(*elements, std::as_bytes(std::span{ indices }), 1), std::invalid_argument);
    device.upload_buffer(*elements, std::as_bytes(std::span{ indices }));
    const std::weak_ptr<Buffer> vertex_lifetime = vertices;
    const std::weak_ptr<Buffer> index_lifetime = elements;

    auto pipeline = device.create_graphics_pipeline({
        .vertex_shader = { R"(#version 460 core
            layout(location = 0) in vec2 position;
            void main() { gl_Position = vec4(position, 0.0, 1.0); }
        )" },
        .fragment_shader = { R"(#version 460 core
            layout(location = 0) out vec4 color;
            void main() { color = vec4(1.0, 0.0, 0.0, 1.0); }
        )" },
        .vertex_layout = {
            .bindings = { { 1, sizeof(glm::vec2) } },
            .attributes = { { 0, 1, VertexFormat::Float32x2, 0 } },
        },
        .debug_name = "offset draw test",
    });

    auto commands = device.create_command_buffer();
    const auto& output = target_->attachments();
    commands->begin();
    commands->begin_rendering({
        .width = output.width,
        .height = output.height,
        .colors = { RenderingAttachment<ColorAttachmentOps>{ output.color, { .load = LoadOp::Clear, .clear = { 0, 0, 1, 1 } } } },
    });
    commands->bind_pipeline(*pipeline);
    EXPECT_THROW(commands->bind_vertex_buffer(1, elements), std::invalid_argument);
    EXPECT_THROW(commands->bind_index_buffer(elements, IndexType::Uint16, 1), std::invalid_argument);
    commands->bind_vertex_buffer(1, std::move(vertices), sizeof(glm::vec2));
    commands->bind_index_buffer(std::move(elements), IndexType::Uint16, sizeof(std::uint16_t));
    EXPECT_THROW(commands->draw_indexed(3, 3), std::invalid_argument);
    commands->draw_indexed(3, 2, 1);
    commands->end_rendering();
    commands->end();
    EXPECT_FALSE(vertex_lifetime.expired());
    EXPECT_FALSE(index_lifetime.expired());

    device.submit(*commands);
    EXPECT_EQ(pixel(64, 64), (Pixel{ 255, 0, 0, 255 }));
    EXPECT_EQ(pixel(2, 2), (Pixel{ 0, 0, 255, 255 }));
    EXPECT_TRUE(vertex_lifetime.expired());
    EXPECT_TRUE(index_lifetime.expired());
}

TEST_F(RHIRenderingTest, RenderTargetKeepsItsOutputAfterRejectedResize) {
    const auto original = target_->attachments();
    EXPECT_EQ(target_->sampled_color_view(), nullptr);
    EXPECT_THROW(target_->resize(0, original.height), std::invalid_argument);
    EXPECT_THROW(target_->resize(original.width, context_->device().limits().max_render_target_height + 1),
                 std::invalid_argument);
    const auto& current = target_->attachments();
    EXPECT_EQ(current.width, original.width);
    EXPECT_EQ(current.height, original.height);
    EXPECT_EQ(current.color, original.color);
    EXPECT_EQ(current.depth, original.depth);

    render::RenderData data;
    data.environment_.clear_color_ = { 0, 1, 0, 1 };
    render_frame(data, current);
    EXPECT_EQ(pixel(64, 64), (Pixel{ 0, 255, 0, 255 }));
}

TEST_F(RHIRenderingTest, PackedDepthTargetExposesAttachmentAndSampledViews) {
    render::RenderTarget target(context_->device(), { .width = 4, .height = 2, .color_format = std::nullopt, .sample_depth = true });
    const auto initial = target.sampled_depth_view();
    const auto& attachments = target.attachments();
    ASSERT_NE(initial, nullptr);
    ASSERT_NE(attachments.depth, nullptr);
    EXPECT_EQ(attachments.color, nullptr);
    EXPECT_EQ(initial->desc().kind, ImageViewUsage::Sampled);
    EXPECT_EQ(initial->desc().aspect, ImageAspect::Depth);
    EXPECT_EQ(attachments.depth->desc().aspect, ImageAspect::DepthStencil);
    EXPECT_EQ(&initial->image(), &attachments.depth->image());

    target.resize(8, 4);
    const auto resized = target.sampled_depth_view();
    ASSERT_NE(resized, nullptr);
    EXPECT_EQ(&resized->image(), &target.attachments().depth->image());
    EXPECT_NE(&resized->image(), &initial->image());
    EXPECT_EQ(initial->image().desc().extent.width, 4u);
}

TEST_F(RHIRenderingTest, SpritesSampleUploadedTexelsAndTheWhiteFallback) {
    render::TextureData image;
    image.width_  = 2;
    image.height_ = 2;
    image.pixels_ = {
        255, 0, 0, 255, 0, 255, 0, 255,
        0, 0, 255, 255, 255, 255, 0, 255,
    };
    const auto texture = renderer_->create_texture(image);
    render::RenderData data;
    // Identity view/projection gives fixed orthographic clip coordinates.
    data.environment_.clear_color_ = { 0, 0, 0, 1 };
    render::SpriteItem uploaded;
    uploaded.world_transform_ = glm::translate(glm::mat4{ 1 }, { -0.5f, 0, 0 })
                                * glm::scale(glm::mat4{ 1 }, { 1, 2, 1 });
    uploaded.texture_ = texture;
    auto fallback = uploaded;
    fallback.world_transform_ = glm::translate(glm::mat4{ 1 }, { 0.5f, 0, 0 })
                                * glm::scale(glm::mat4{ 1 }, { 1, 2, 1 });
    fallback.texture_ = {};
    data.sprites_ = { uploaded, fallback };
    render_frame(data, target_->attachments());
    // These locations are inside the clamped constant region of each texel,
    // so linear filtering produces the exact uploaded color without a tolerance.
    EXPECT_EQ(pixel(8, 16), (Pixel{ 255, 0, 0, 255 }));
    EXPECT_EQ(pixel(55, 16), (Pixel{ 0, 255, 0, 255 }));
    EXPECT_EQ(pixel(8, 111), (Pixel{ 0, 0, 255, 255 }));
    EXPECT_EQ(pixel(55, 111), (Pixel{ 255, 255, 0, 255 }));
    EXPECT_EQ(pixel(96, 64), (Pixel{ 255, 255, 255, 255 }));
}

TEST_F(RHIRenderingTest, DirectionalShadowComparisonDarkensOnlyTheOccludedReceiverAfterMapResize) {
    const auto mesh = renderer_->create_mesh(quad());
    const auto material = renderer_->create_material({ .base_color_factor_ = { 1, 1, 1, 1 }, .metallic_factor_ = 0.0f, .roughness_factor_ = 1.0f });
    render::RenderData data;
    data.camera_.position_   = { 0, 0, 4 };
    data.camera_.view_       = glm::lookAt(data.camera_.position_, glm::vec3{ 0 }, glm::vec3{ 0, 1, 0 });
    data.camera_.projection_ = glm::ortho(-1.0f, 1.0f, -1.0f, 1.0f, 0.1f, 10.0f);
    data.environment_.ambient_color_ = { 0.125f, 0.125f, 0.125f };
    data.environment_.clear_color_ = { 1, 0, 1, 1 };
    data.directional_light_ = render::DirectionalLight{};
    auto& light = *data.directional_light_;
    light.direction_           = { 1, 0, -1 };
    light.intensity_           = 0.5f;
    light.shadow_.enabled_     = false;
    light.shadow_.max_distance_ = 10.0f;
    light.shadow_.normal_bias_ = 0.0f;
    data.meshes_.push_back({ .mesh_ = mesh, .materials_ = { material } });
    data.meshes_.push_back({ .mesh_            = mesh,
                           .materials_       = { material },
                           .world_transform_ = glm::translate(glm::mat4{ 1 }, { 0, 0, 0.5f })
                                               * glm::scale(glm::mat4{ 1 }, { 0.2f, 0.2f, 1 }) });
    // The camera sees the occluder at x=0. Light rays cast its shadow at x=0.5.
    // Both sampled points lie on the receiver and away from every polygon edge.
    render_frame(data, target_->attachments());
    const auto unshadowed = pixel(96, 64);
    EXPECT_EQ(pixel(24, 64), unshadowed);
    ASSERT_GT(unshadowed[0], 32);
    const Pixel ambient_only{ 32, 32, 32, 255 }; // round(0.125 * 255)
    for (const auto size: { 128u, 256u }) {
        SCOPED_TRACE(size);
        light.shadow_.enabled_  = true;
        light.shadow_.map_size_ = size;
        render_frame(data, target_->attachments());
        EXPECT_EQ(pixel(96, 64), ambient_only);
        EXPECT_EQ(pixel(24, 64), unshadowed);
    }
    light.shadow_.enabled_ = false;
    render_frame(data, target_->attachments());
    EXPECT_EQ(pixel(96, 64), unshadowed);
    EXPECT_EQ(pixel(24, 64), unshadowed);
}

TEST_F(RHIRenderingTest, SpriteLoadsSceneColorAndDepthAcrossScopesAndFrames) {
    const auto mesh = renderer_->create_mesh(quad());
    const auto material = renderer_->create_material({ .base_color_factor_ = { 1, 0, 0, 1 } });
    render::RenderData data;
    data.environment_.ambient_color_ = { 1, 1, 1 };
    data.environment_.clear_color_ = { 0, 0, 1, 1 };
    data.meshes_.push_back({ .mesh_ = mesh, .materials_ = { material },
        .world_transform_ = glm::translate(glm::mat4{ 1 }, { -0.5f, 0, -0.5f }) *
                            glm::scale(glm::mat4{ 1 }, { 0.5f, 1, 1 }) });
    render::SpriteItem sprite;
    sprite.color_ = { 0, 1, 0, 0.5f };
    data.sprites_.push_back(sprite);

    render_frame(data, target_->attachments());
    EXPECT_EQ(pixel(48, 64), (Pixel{ 255, 0, 0, 255 }));
    const auto blended = pixel(80, 64);
    EXPECT_EQ(blended[0], 0);
    EXPECT_NEAR(blended[1], 186, 2);
    EXPECT_NEAR(blended[2], 186, 2);

    // The previous Sprite pass disabled depth writes. The next clear must still reset depth.
    data.meshes_.clear();
    render_frame(data, target_->attachments());
    EXPECT_EQ(pixel(48, 64), pixel(80, 64));
}

TEST_F(RHIRenderingTest, RenderingRequiresAnActiveFrame) {
    render::RenderData data;
    EXPECT_THROW(renderer_->render(data, target_->attachments()), std::logic_error);
    EXPECT_THROW(renderer_->end_frame(), std::logic_error);

    // 一帧内可以渲染多次；同一帧不能重复 begin。
    renderer_->begin_frame();
    EXPECT_THROW(renderer_->begin_frame(), std::logic_error);
    data.environment_.clear_color_ = { 1, 0, 0, 1 };
    renderer_->render(data, target_->attachments());
    data.environment_.clear_color_ = { 0, 0, 1, 1 };
    renderer_->render(data, target_->attachments());
    renderer_->end_frame();
    EXPECT_EQ(pixel(64, 64), (Pixel{ 0, 0, 255, 255 }));
}

TEST_F(RHIRenderingTest, ExecuteGraphSupportsScenePassesHooksAndMRTOnOpenGL) {
    // 1. Verify RenderHooks::after_scene can inject a pass on top of MainTargetData.
    {
        render::RenderData data;
        data.environment_.clear_color_ = { 1, 0, 0, 1 };

        render::RenderHooks hooks;
        bool hook_executed = false;
        hooks.after_scene = [&](render::fg::FrameGraph& fg, render::fg::Blackboard& bb) {
            const auto& main = bb.get<render::MainTargetData>();
            struct Empty {};
            fg.add_graphics_pass<Empty>("ClearGreenHook",
                [&](render::fg::GraphicsBuilder& b, Empty&) {
                    b.write_color(0, main.color, { .load = LoadOp::Clear, .clear = { 0, 1, 0, 1 } });
                    b.read_depth(main.depth);
                },
                [&](const Empty&, const render::fg::Resources&, render::RenderContext&) { hook_executed = true; });
        };

        renderer_->begin_frame();
        renderer_->render(data, target_->attachments(), hooks);
        renderer_->end_frame();

        EXPECT_TRUE(hook_executed);
        EXPECT_EQ(pixel(64, 64), (Pixel{ 0, 255, 0, 255 }));
    }

    // 2. Verify Renderer::execute_graph() with 2-slot MRT on OpenGL backend.
    {
        auto& device = context_->device();
        auto rt0 = device.create_image({ .extent = { 32, 32, 1 }, .usage = ImageUsage::ColorAttachment | ImageUsage::Sampled });
        auto rt1 = device.create_image({ .extent = { 32, 32, 1 }, .usage = ImageUsage::ColorAttachment | ImageUsage::Sampled });
        auto rt0_view = device.create_default_image_view(rt0, ImageViewUsage::Sampled);
        auto rt1_view = device.create_default_image_view(rt1, ImageViewUsage::Sampled);

        renderer_->begin_frame();
        renderer_->execute_graph([&](render::fg::FrameGraph& fg, render::fg::Blackboard&) {
            const auto h0 = fg.import_image("MRT0", rt0, ResourceUsage::Undefined, ResourceUsage::FragmentShaderRead);
            const auto h1 = fg.import_image("MRT1", rt1, ResourceUsage::Undefined, ResourceUsage::FragmentShaderRead);
            struct Empty {};
            fg.add_graphics_pass<Empty>("MRTPass",
                [&](render::fg::GraphicsBuilder& b, Empty&) {
                    b.write_color(0, h0, { .load = LoadOp::Clear, .clear = { 1, 0, 0, 1 } });
                    b.write_color(1, h1, { .load = LoadOp::Clear, .clear = { 0, 0, 1, 1 } });
                },
                [](const Empty&, const render::fg::Resources&, render::RenderContext&) {});
        });
        renderer_->end_frame();

        Pixel p0{};
        Pixel p1{};
        glGetTextureSubImage(gl::require_opengl_image_view(*rt0_view).native_texture(),
                             0, 16, 16, 0, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, 4, p0.data());
        glGetTextureSubImage(gl::require_opengl_image_view(*rt1_view).native_texture(),
                             0, 16, 16, 0, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, 4, p1.data());
        EXPECT_EQ(p0, (Pixel{ 255, 0, 0, 255 }));
        EXPECT_EQ(p1, (Pixel{ 0, 0, 255, 255 }));
    }
}

TEST_F(RHIRenderingTest, ScissorAndUNorm8x4VertexAttributeClipAndNormalizeColors) {
    auto& device = context_->device();
    struct ColorVert {
        glm::vec2 pos;
        std::array<std::uint8_t, 4> rgba;
    };
    const ColorVert verts[]{
        { { -1.0f, -1.0f }, { 255, 0, 0, 255 } },
        { {  1.0f, -1.0f }, { 255, 0, 0, 255 } },
        { {  1.0f,  1.0f }, { 255, 0, 0, 255 } },
        { { -1.0f,  1.0f }, { 255, 0, 0, 255 } },
    };
    const std::uint16_t indices[]{ 0, 1, 2, 2, 3, 0 };

    auto vb = device.create_buffer({ .size_bytes = sizeof(verts), .usage = BufferUsage::Vertex });
    auto ib = device.create_buffer({ .size_bytes = sizeof(indices), .usage = BufferUsage::Index });
    device.upload_buffer(*vb, std::as_bytes(std::span{ verts }));
    device.upload_buffer(*ib, std::as_bytes(std::span{ indices }));

    auto pipeline = device.create_graphics_pipeline({
        .vertex_shader = { R"(#version 460 core
            layout(location = 0) in vec2 a_pos;
            layout(location = 1) in vec4 a_col;
            layout(location = 0) out vec4 v_col;
            void main() {
                v_col = a_col;
                gl_Position = vec4(a_pos, 0.0, 1.0);
            }
        )" },
        .fragment_shader = { R"(#version 460 core
            layout(location = 0) in vec4 v_col;
            layout(location = 0) out vec4 o_col;
            void main() { o_col = v_col; }
        )" },
        .vertex_layout = {
            .bindings   = { { 0, sizeof(ColorVert) } },
            .attributes = {
                { 0, 0, VertexFormat::Float32x2, offsetof(ColorVert, pos) },
                { 1, 0, VertexFormat::UNorm8x4,  offsetof(ColorVert, rgba) },
            },
        },
        .debug_name = "scissor unorm8x4 test",
    });

    const auto& output = target_->attachments();
    auto commands      = device.create_command_buffer();
    commands->begin();
    commands->begin_rendering({
        .width  = output.width,
        .height = output.height,
        .colors = { RenderingAttachment<ColorAttachmentOps>{
            output.color, { .load = LoadOp::Clear, .clear = { 0, 0, 1, 1 } } } },
    });
    commands->bind_pipeline(*pipeline);
    commands->set_scissor(32, 32, 64, 64);
    commands->bind_vertex_buffer(0, std::move(vb));
    commands->bind_index_buffer(std::move(ib), IndexType::Uint16);
    commands->draw_indexed(6);
    commands->end_rendering();
    commands->end();
    device.submit(*commands);

    EXPECT_EQ(pixel(64, 64), (Pixel{ 255, 0, 0, 255 }));
    EXPECT_EQ(pixel(16, 16), (Pixel{ 0, 0, 255, 255 }));
}

TEST_F(RHIRenderingTest, R32UIntClearDrawAndCopyImageToBufferReadback) {
    auto& device = context_->device();
    auto id_image = device.create_image({
        .format     = ImageFormat::R32UInt,
        .extent     = { 64, 64, 1 },
        .usage      = ImageUsage::ColorAttachment | ImageUsage::TransferSource,
        .debug_name = "pick id test",
    });
    auto id_view = device.create_default_image_view(id_image, ImageViewUsage::ColorAttachment);

    auto staging = device.create_buffer({
        .size_bytes = sizeof(std::uint32_t) * 2,
        .usage      = BufferUsage::TransferDst,
        .memory     = BufferMemory::HostVisible,
    });

    const glm::vec2 verts[]{ { -1.0f, -1.0f }, { 1.0f, -1.0f }, { 1.0f, 1.0f }, { -1.0f, 1.0f } };
    const std::uint16_t indices[]{ 0, 1, 2, 2, 3, 0 };
    auto vb = device.create_buffer({ .size_bytes = sizeof(verts), .usage = BufferUsage::Vertex });
    auto ib = device.create_buffer({ .size_bytes = sizeof(indices), .usage = BufferUsage::Index });
    device.upload_buffer(*vb, std::as_bytes(std::span{ verts }));
    device.upload_buffer(*ib, std::as_bytes(std::span{ indices }));

    auto pipeline = device.create_graphics_pipeline({
        .vertex_shader = { R"(#version 460 core
            layout(location = 0) in vec2 a_pos;
            void main() { gl_Position = vec4(a_pos, 0.0, 1.0); }
        )" },
        .fragment_shader = { R"(#version 460 core
            layout(location = 0) out uint o_id;
            void main() { o_id = 0x12345678u; }
        )" },
        .vertex_layout = {
            .bindings   = { { 0, sizeof(glm::vec2) } },
            .attributes = { { 0, 0, VertexFormat::Float32x2, 0 } },
        },
        .attachment_formats = { .color_formats = { ImageFormat::R32UInt }, .color_count = 1 },
        .debug_name = "r32uint test",
    });

    auto commands = device.create_command_buffer();
    commands->begin();
    commands->begin_rendering({
        .width  = 64,
        .height = 64,
        .colors = { RenderingAttachment<ColorAttachmentOps>{
            id_view, { .load = LoadOp::Clear, .clear = glm::uvec4{ 42u, 0u, 0u, 0u } } } },
    });
    commands->bind_pipeline(*pipeline);
    commands->set_scissor(16, 16, 32, 32);
    commands->bind_vertex_buffer(0, std::move(vb));
    commands->bind_index_buffer(std::move(ib), IndexType::Uint16);
    commands->draw_indexed(6);
    commands->end_rendering();
    commands->copy_image_to_buffer(*id_image, *staging, { .x = 32, .y = 32, .width = 1, .height = 1, .buffer_offset_bytes = 0 });
    commands->copy_image_to_buffer(*id_image, *staging, { .x = 8,  .y = 8,  .width = 1, .height = 1, .buffer_offset_bytes = sizeof(std::uint32_t) });
    commands->end();

    auto fence = device.create_fence();
    device.submit(*commands, fence.get());
    device.wait(*fence);

    std::uint32_t hit_id = 0;
    std::uint32_t miss_id = 0;
    std::memcpy(&hit_id,  staging->mapped().data(), sizeof(hit_id));
    std::memcpy(&miss_id, staging->mapped().data() + sizeof(std::uint32_t), sizeof(miss_id));
    EXPECT_EQ(hit_id, 0x12345678u);
    EXPECT_EQ(miss_id, 42u);
}

TEST_F(RHIRenderingTest, RendererPickPassResolvesFrontMostMeshAndBackground) {
    render::MeshData quad;
    quad.vertices_ = {
        { { -0.5f, -0.5f, 0.0f }, { 0.0f, 0.0f, 1.0f } },
        { {  0.5f, -0.5f, 0.0f }, { 0.0f, 0.0f, 1.0f } },
        { {  0.5f,  0.5f, 0.0f }, { 0.0f, 0.0f, 1.0f } },
        { { -0.5f,  0.5f, 0.0f }, { 0.0f, 0.0f, 1.0f } },
    };
    quad.indices_ = { 0, 1, 2, 2, 3, 0 };
    const auto mesh = renderer_->create_mesh(quad);
    const auto mat  = renderer_->create_material(render::Material{});

    render::RenderData scene;
    scene.camera_.view_       = glm::mat4(1.0f);
    scene.camera_.projection_ = glm::ortho(-1.0f, 1.0f, -1.0f, 1.0f, 0.1f, 10.0f);
    scene.camera_.position_   = { 0.0f, 0.0f, 0.0f };
    // Farther mesh (z = -5) with entity_id 10, closer mesh (z = -2) with entity_id 20.
    scene.meshes_.push_back({ mesh, { mat }, glm::translate(glm::mat4(1.0f), { 0.0f, 0.0f, -5.0f }), 10u });
    scene.meshes_.push_back({ mesh, { mat }, glm::translate(glm::mat4(1.0f), { 0.0f, 0.0f, -2.0f }), 20u });

    const auto& attachments = target_->attachments();
    const auto run_pick = [&](std::uint32_t px, std::uint32_t py) {
        renderer_->begin_frame();
        renderer_->execute_graph([&](render::fg::FrameGraph& fg, render::fg::Blackboard& bb) {
            bb.add<render::MainTargetData>(render::import_render_attachments(fg, "PickTarget", attachments));
            renderer_->add_scene_passes(fg, bb, scene);
            renderer_->add_pick_passes(fg, bb, scene, { px, py });
        });
        renderer_->end_frame();
        return renderer_->wait_and_read_pick_id();
    };

    // Center pixel hits the closer mesh (entity_id 20), corner pixel hits background (0).
    EXPECT_EQ(run_pick(attachments.width / 2, attachments.height / 2), 20u);
    EXPECT_EQ(run_pick(2, 2), 0u);
}

TEST_F(RHIRenderingTest, DebugPassDrawsLines) {
    render::RenderData scene;
    scene.environment_.clear_color_ = { 0.0f, 0.0f, 0.0f, 1.0f };
    scene.camera_.position_         = { 0.0f, 3.0f, 5.0f };
    scene.camera_.view_             = glm::lookAt(scene.camera_.position_, { 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f });
    scene.camera_.projection_       = glm::perspective(glm::radians(45.0f), 1.0f, 0.1f, 50.0f);

    render::DebugDrawData debug_data;
    debug_data.lines.push_back({
        .start        = { -1.0f, 0.0f, 0.0f },
        .end          = {  1.0f, 0.0f, 0.0f },
        .color        = { 0.0f, 1.0f, 0.0f, 1.0f },
        .depth_tested = false,
    });

    const auto& attachments = target_->attachments();
    renderer_->begin_frame();
    renderer_->execute_graph([&](render::fg::FrameGraph& fg, render::fg::Blackboard& bb) {
        bb.add<render::MainTargetData>(render::import_render_attachments(fg, "DebugTarget", attachments));
        renderer_->add_scene_passes(fg, bb, scene);
        renderer_->add_debug_pass(fg, bb, scene.camera_, debug_data);
    });
    renderer_->end_frame();

    const auto center = pixel(attachments.width / 2, attachments.height / 2);
    EXPECT_GT(center[1], 200u);
    EXPECT_LT(center[0], 30u);
}

TEST_F(RHIRenderingTest, SkyboxPassDrawsProceduralAndEquirectangularSky) {
    render::RenderData scene;
    scene.environment_.clear_color_    = { 0.0f, 0.0f, 0.0f, 1.0f };
    scene.environment_.skybox_enabled_ = true;
    scene.camera_.position_            = { 0.0f, 0.0f, 0.0f };
    scene.camera_.view_                = glm::lookAt(scene.camera_.position_, { 0.0f, 1.0f, -2.0f }, { 0.0f, 1.0f, 0.0f });
    scene.camera_.projection_          = glm::perspective(glm::radians(45.0f), 1.0f, 0.1f, 50.0f);

    const auto& attachments = target_->attachments();
    renderer_->begin_frame();
    renderer_->execute_graph([&](render::fg::FrameGraph& fg, render::fg::Blackboard& bb) {
        bb.add<render::MainTargetData>(render::import_render_attachments(fg, "SkyboxProcedural", attachments));
        renderer_->add_scene_passes(fg, bb, scene);
    });
    renderer_->end_frame();

    const auto procedural_center = pixel(attachments.width / 2, attachments.height / 2);
    EXPECT_GT(procedural_center[2], 120u);
    EXPECT_GT(procedural_center[2], procedural_center[0]);

    // Now test Equirectangular RGBA32Float skybox texture.
    const float green_hdr[4 * 2 * 4]{
        0.0f, 1.0f, 0.0f, 1.0f,   0.0f, 1.0f, 0.0f, 1.0f,   0.0f, 1.0f, 0.0f, 1.0f,   0.0f, 1.0f, 0.0f, 1.0f,
        0.0f, 1.0f, 0.0f, 1.0f,   0.0f, 1.0f, 0.0f, 1.0f,   0.0f, 1.0f, 0.0f, 1.0f,   0.0f, 1.0f, 0.0f, 1.0f,
    };
    render::TextureData hdr_tex;
    hdr_tex.width_  = 4;
    hdr_tex.height_ = 2;
    hdr_tex.format_ = render::TextureFormat::RGBA32Float;
    const auto hdr_bytes = std::as_bytes(std::span{ green_hdr });
    hdr_tex.pixels_.resize(hdr_bytes.size());
    std::memcpy(hdr_tex.pixels_.data(), hdr_bytes.data(), hdr_bytes.size());
    scene.environment_.skybox_ = renderer_->create_texture(hdr_tex);

    renderer_->begin_frame();
    renderer_->execute_graph([&](render::fg::FrameGraph& fg, render::fg::Blackboard& bb) {
        bb.add<render::MainTargetData>(render::import_render_attachments(fg, "SkyboxEquirect", attachments));
        renderer_->add_scene_passes(fg, bb, scene);
    });
    renderer_->end_frame();

    EXPECT_EQ(pixel(attachments.width / 2, attachments.height / 2), (Pixel{ 0, 255, 0, 255 }));
}

TEST_F(RHIRenderingTest, HDRBloomAndToneMappingSpreadsBrightGlowAndCompressesRange) {
    render::RenderData scene;
    scene.environment_.clear_color_     = { 0.0f, 0.0f, 0.0f, 1.0f };
    scene.environment_.hdr_enabled_     = true;
    scene.environment_.bloom_enabled_   = true;
    scene.environment_.bloom_threshold_ = 1.0f;
    scene.environment_.bloom_intensity_ = 0.25f;
    scene.environment_.exposure_        = 1.0f;
    scene.camera_.view_                 = glm::mat4(1.0f);
    scene.camera_.projection_           = glm::ortho(-1.0f, 1.0f, -1.0f, 1.0f, -1.0f, 1.0f);
    scene.camera_.position_             = { 0.0f, 0.0f, 0.0f };
    // Small bright HDR sprite at center (width 0.3 in NDC -> ~19px wide on 128x128).
    scene.sprites_.push_back({
        .color_           = { 2.5f, 2.5f, 2.5f, 1.0f },
        .world_transform_ = glm::scale(glm::mat4(1.0f), { 0.3f, 0.3f, 1.0f }),
    });

    const auto& attachments = target_->attachments();
    renderer_->begin_frame();
    renderer_->execute_graph([&](render::fg::FrameGraph& fg, render::fg::Blackboard& bb) {
        bb.add<render::MainTargetData>(render::import_render_attachments(fg, "HDRTarget", attachments));
        renderer_->add_scene_passes(fg, bb, scene);
    });
    renderer_->end_frame();

    const auto center = pixel(attachments.width / 2, attachments.height / 2);
    const auto halo   = pixel(attachments.width / 2 + 24, attachments.height / 2);
    const auto corner = pixel(2, 2);
    EXPECT_GT(center[0], 220u);
    EXPECT_GT(halo[0], corner[0]);
    EXPECT_LT(halo[0], center[0]);
}

TEST_F(RHIRenderingTest, DeferredPBRPointLightIlluminatesLocallyByRange) {
    const auto mesh     = renderer_->create_mesh(quad());
    const auto material = renderer_->create_material({ .base_color_factor_ = { 1.0f, 1.0f, 1.0f, 1.0f }, .metallic_factor_ = 0.0f, .roughness_factor_ = 0.8f });
    render::RenderData scene;
    scene.camera_.position_   = { 0.0f, 0.0f, 2.0f };
    scene.camera_.view_       = glm::lookAt(scene.camera_.position_, glm::vec3{ 0.0f }, glm::vec3{ 0.0f, 1.0f, 0.0f });
    scene.camera_.projection_ = glm::ortho(-2.0f, 2.0f, -2.0f, 2.0f, 0.1f, 10.0f);
    scene.environment_.ambient_color_ = { 0.0f, 0.0f, 0.0f };
    scene.environment_.clear_color_   = { 0.0f, 0.0f, 0.0f, 1.0f };
    scene.environment_.hdr_enabled_   = true;
    scene.environment_.bloom_enabled_ = false;
    scene.meshes_.push_back({
        .mesh_            = mesh,
        .materials_       = { material },
        .world_transform_ = glm::scale(glm::mat4{ 1.0f }, { 2.0f, 2.0f, 1.0f }),
    });
    scene.point_lights_.push_back({
        .position_  = { -1.2f, 0.0f, 0.5f },
        .color_     = { 1.0f, 0.2f, 0.1f },
        .intensity_ = 6.0f,
        .range_     = 1.5f,
    });

    render_frame(scene, target_->attachments());
    const auto lit  = pixel(26, 64);  // near x = -1.2
    const auto dark = pixel(110, 64); // near x = +1.4 (beyond range 1.5)
    EXPECT_GT(lit[0], 100u);
    EXPECT_GT(lit[0], lit[2]);
    EXPECT_LT(dark[0], 5u);
}

TEST_F(RHIRenderingTest, ComputeShaderWritesCubeMapFacesAndReadsBack) {
    static constexpr const char* kCubeFillComp = R"glsl(
#version 460 core
layout (local_size_x = 1, local_size_y = 1, local_size_z = 1) in;
layout (rgba8, binding = 0) uniform writeonly imageCube o_cube;
void main() {
    ivec3 coord = ivec3(gl_GlobalInvocationID.xyz);
    imageStore(o_cube, coord, vec4(float(coord.z) / 5.0, 1.0, 0.0, 1.0));
}
)glsl";

    auto& device = context_->device();
    auto cube = device.create_image({
        .format          = ImageFormat::RGBA8UNorm,
        .extent          = { 4, 4, 1 },
        .mip_levels      = 1,
        .array_layers    = 6,
        .usage           = ImageUsage::Storage | ImageUsage::Sampled | ImageUsage::TransferSource,
        .cube_compatible = true,
        .debug_name      = "TestCubeMap",
    });
    auto storage_view = device.create_default_image_view(cube, ImageViewUsage::Storage);
    auto pipeline     = device.create_compute_pipeline({
        .compute_shader = { kCubeFillComp },
        .debug_name     = "TestCubeFill",
    });
    auto readback = device.create_buffer({
        .size_bytes = 4 * 4 * 4 * 2,
        .usage      = BufferUsage::TransferDst,
        .memory     = BufferMemory::HostVisible,
    });

    auto cmd   = device.create_command_buffer();
    auto fence = device.create_fence();
    cmd->begin();
    cmd->bind_compute_pipeline(*pipeline);
    cmd->bind_storage_image(0, *storage_view);
    cmd->dispatch(4, 4, 6);
    const ImageBarrier barrier{
        .image  = cube.get(),
        .before = ResourceUsage::ComputeShaderWrite,
        .after  = ResourceUsage::TransferSrc,
    };
    cmd->pipeline_barrier({ .images = std::span{ &barrier, 1 } });
    cmd->copy_image_to_buffer(*cube, *readback, { .array_layer = 0, .width = 4, .height = 4, .buffer_offset_bytes = 0 });
    cmd->copy_image_to_buffer(*cube, *readback, { .array_layer = 5, .width = 4, .height = 4, .buffer_offset_bytes = 64 });
    cmd->end();
    device.submit(*cmd, fence.get());
    device.wait(*fence);

    const auto* bytes = reinterpret_cast<const std::uint8_t*>(readback->mapped().data());
    ASSERT_NE(bytes, nullptr);
    EXPECT_EQ(bytes[0], 0u);
    EXPECT_EQ(bytes[1], 255u);
    EXPECT_EQ(bytes[64], 255u);
    EXPECT_EQ(bytes[65], 255u);
}

TEST_F(RHIRenderingTest, DeferredPBRIBLIlluminatesMetallicSurfaceFromEnvironmentWithoutDirectLights) {
    const auto mesh     = renderer_->create_mesh(quad());
    const auto material = renderer_->create_material({
        .base_color_factor_ = { 1.0f, 0.85f, 0.6f, 1.0f },
        .metallic_factor_   = 1.0f,
        .roughness_factor_  = 0.15f,
    });
    render::RenderData scene;
    scene.camera_.position_   = { 0.0f, 0.0f, 2.0f };
    scene.camera_.view_       = glm::lookAt(scene.camera_.position_, glm::vec3{ 0.0f }, glm::vec3{ 0.0f, 1.0f, 0.0f });
    scene.camera_.projection_ = glm::ortho(-1.0f, 1.0f, -1.0f, 1.0f, 0.1f, 10.0f);
    scene.environment_.ambient_color_  = { 0.0f, 0.0f, 0.0f };
    scene.environment_.clear_color_    = { 0.0f, 0.0f, 0.0f, 1.0f };
    scene.environment_.skybox_enabled_ = true;
    scene.environment_.hdr_enabled_    = true;
    scene.environment_.bloom_enabled_  = false;
    scene.environment_.ibl_intensity_  = 1.0f;
    scene.meshes_.push_back({ .mesh_ = mesh, .materials_ = { material } });

    render_frame(scene, target_->attachments());
    const auto lit = pixel(64, 64);
    EXPECT_GT(lit[0], 40u);
    EXPECT_GT(lit[1], 30u);
    EXPECT_GT(lit[2], 20u);

    scene.environment_.ibl_intensity_ = 0.0f;
    render_frame(scene, target_->attachments());
    const auto unlit = pixel(64, 64);
    EXPECT_LT(unlit[0], 5u);
    EXPECT_LT(unlit[1], 5u);
    EXPECT_LT(unlit[2], 5u);
}

TEST_F(RHIRenderingTest, PBRTexturedBaseColorAndAlphaMaskDiscard) {
    render::TextureData tex_data;
    tex_data.width_      = 2;
    tex_data.height_     = 1;
    tex_data.format_     = render::TextureFormat::RGBA8_SRGB;
    tex_data.min_filter_ = render::TextureFilter::Nearest;
    tex_data.mag_filter_ = render::TextureFilter::Nearest;
    tex_data.wrap_u_     = render::TextureWrap::ClampToEdge;
    tex_data.wrap_v_     = render::TextureWrap::ClampToEdge;
    // Left texel: opaque green; right texel: transparent red (discarded by AlphaMask).
    tex_data.pixels_ = { 0, 255, 0, 255, 255, 0, 0, 0 };

    const auto tex  = renderer_->create_texture(tex_data);
    const auto mesh = renderer_->create_mesh(quad());
    const auto mat  = renderer_->create_material({
        .base_color_factor_  = { 1.0f, 1.0f, 1.0f, 1.0f },
        .base_color_texture_ = tex,
        .alpha_mode_         = render::AlphaMode::Mask,
        .alpha_cutoff_       = 0.5f,
    });

    render::RenderData scene;
    scene.environment_.ambient_color_ = { 1, 1, 1 };
    scene.environment_.clear_color_   = { 0, 0, 1, 1 };
    scene.meshes_.push_back({ .mesh_ = mesh, .materials_ = { mat } });

    render_frame(scene, target_->attachments());
    EXPECT_EQ(pixel(32, 64), (Pixel{ 0, 255, 0, 255 }));
    EXPECT_EQ(pixel(96, 64), (Pixel{ 0, 0, 255, 255 }));
}

TEST_F(RHIRenderingTest, PBRDoubleSidedRendersBackface) {
    render::MeshData back_quad = quad();
    back_quad.indices_         = { 0, 3, 2, 2, 1, 0 }; // CW winding (backface)
    const auto mesh            = renderer_->create_mesh(back_quad);
    const auto single_sided    = renderer_->create_material({
        .base_color_factor_ = { 1, 0, 0, 1 },
        .double_sided_      = false,
    });
    const auto double_sided = renderer_->create_material({
        .base_color_factor_ = { 1, 0, 0, 1 },
        .double_sided_      = true,
    });

    render::RenderData scene;
    scene.environment_.ambient_color_ = { 1, 1, 1 };
    scene.environment_.clear_color_   = { 0, 0, 1, 1 };
    scene.meshes_.push_back({ .mesh_ = mesh, .materials_ = { single_sided } });

    render_frame(scene, target_->attachments());
    EXPECT_EQ(pixel(64, 64), (Pixel{ 0, 0, 255, 255 })); // culled

    scene.meshes_[0].materials_ = { double_sided };
    render_frame(scene, target_->attachments());
    EXPECT_EQ(pixel(64, 64), (Pixel{ 255, 0, 0, 255 })); // rendered
}

TEST_F(RHIRenderingTest, SubMeshMultiMaterialRendersDistinctSlots) {
    render::MeshData split;
    split.vertices_ = {
        { { -1, -1, 0 }, { 0, 0, 1 }, { 0, 0 }, { 1, 0, 0, 1 } },
        { {  0, -1, 0 }, { 0, 0, 1 }, { 0.5f, 0 }, { 1, 0, 0, 1 } },
        { {  0,  1, 0 }, { 0, 0, 1 }, { 0.5f, 1 }, { 1, 0, 0, 1 } },
        { { -1,  1, 0 }, { 0, 0, 1 }, { 0, 1 }, { 1, 0, 0, 1 } },
        { {  1, -1, 0 }, { 0, 0, 1 }, { 1, 0 }, { 1, 0, 0, 1 } },
        { {  1,  1, 0 }, { 0, 0, 1 }, { 1, 1 }, { 1, 0, 0, 1 } },
    };
    split.indices_   = { 0, 1, 2, 2, 3, 0, 1, 4, 5, 5, 2, 1 };
    split.submeshes_ = {
        { .index_offset_ = 0, .index_count_ = 6, .material_slot_ = 0 },
        { .index_offset_ = 6, .index_count_ = 6, .material_slot_ = 1 },
    };

    const auto mesh  = renderer_->create_mesh(split);
    const auto red   = renderer_->create_material({ .base_color_factor_ = { 1, 0, 0, 1 } });
    const auto green = renderer_->create_material({ .base_color_factor_ = { 0, 1, 0, 1 } });

    render::RenderData scene;
    scene.environment_.ambient_color_ = { 1, 1, 1 };
    scene.environment_.clear_color_   = { 0, 0, 0, 1 };
    scene.meshes_.push_back({ .mesh_ = mesh, .materials_ = { red, green } });

    render_frame(scene, target_->attachments());
    EXPECT_EQ(pixel(32, 64), (Pixel{ 255, 0, 0, 255 }));
    EXPECT_EQ(pixel(96, 64), (Pixel{ 0, 255, 0, 255 }));
}

TEST_F(RHIRenderingTest, ForwardTransparentPassBlendsOverOpaqueBackToFront) {
    const auto mesh        = renderer_->create_mesh(quad());
    const auto opaque_blue = renderer_->create_material({ .base_color_factor_ = { 0, 0, 1, 1 } });
    const auto glass_red   = renderer_->create_material({
        .base_color_factor_ = { 1, 0, 0, 0.5f },
        .alpha_mode_        = render::AlphaMode::Blend,
    });

    render::RenderData scene;
    scene.camera_.position_           = { 0, 0, 4 };
    scene.camera_.view_               = glm::lookAt(scene.camera_.position_, glm::vec3{ 0 }, glm::vec3{ 0, 1, 0 });
    scene.camera_.projection_         = glm::ortho(-1.0f, 1.0f, -1.0f, 1.0f, 0.1f, 10.0f);
    scene.environment_.ambient_color_ = { 1, 1, 1 };
    scene.environment_.clear_color_   = { 0, 0, 0, 1 };
    // Opaque blue at z = -1, transparent red at z = 0 (closer to camera).
    scene.meshes_.push_back({
        .mesh_            = mesh,
        .materials_       = { opaque_blue },
        .world_transform_ = glm::translate(glm::mat4{ 1 }, { 0, 0, -1 }),
    });
    scene.meshes_.push_back({
        .mesh_            = mesh,
        .materials_       = { glass_red },
        .world_transform_ = glm::mat4{ 1 },
    });

    render_frame(scene, target_->attachments());
    const auto blended = pixel(64, 64);
    EXPECT_NEAR(blended[0], 186, 4); // sRGB(~0.5 linear)
    EXPECT_EQ(blended[1], 0u);
    EXPECT_NEAR(blended[2], 186, 4);
}

TEST_F(RHIRenderingTest, MipmapsAndAnisotropyGenerateFullMipChain) {
    auto& device = context_->device();
    EXPECT_GE(device.limits().max_sampler_anisotropy, 1.0f);

    // 4x4 checkerboard -> 3 mip levels (4x4, 2x2, 1x1).
    std::vector<std::uint8_t> pixels(4 * 4 * 4, 255);
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            const std::uint8_t v = ((x + y) % 2 == 0) ? 255 : 0;
            const std::size_t i  = static_cast<std::size_t>((y * 4 + x) * 4);
            pixels[i + 0]        = v;
            pixels[i + 1]        = v;
            pixels[i + 2]        = v;
            pixels[i + 3]        = 255;
        }
    }

    auto image = device.create_image({
        .format     = ImageFormat::RGBA8UNorm,
        .extent     = { 4, 4, 1 },
        .mip_levels = 3,
        .usage      = ImageUsage::Sampled | ImageUsage::TransferDestination,
    });
    device.upload_image(*image, { .bytes = std::as_bytes(std::span{ pixels }) });
    device.generate_mipmaps(*image);

    auto view = device.create_default_image_view(image, ImageViewUsage::Sampled);
    EXPECT_EQ(view->desc().range.mip_level_count, 3u);

    Pixel mip2{};
    const GLuint native = gl::require_opengl_image_view(*view).native_texture();
    glGetTextureImage(native, 2, GL_RGBA, GL_UNSIGNED_BYTE, static_cast<GLsizei>(mip2.size()), mip2.data());
    EXPECT_NEAR(mip2[0], 128, 2);
    EXPECT_NEAR(mip2[1], 128, 2);
    EXPECT_NEAR(mip2[2], 128, 2);
    EXPECT_EQ(mip2[3], 255u);

    // Also verify high-level TextureData with generate_mipmaps_ + large max_anisotropy_ clamps safely.
    render::TextureData tex_data;
    tex_data.width_            = 4;
    tex_data.height_           = 4;
    tex_data.format_           = render::TextureFormat::RGBA8_SRGB;
    tex_data.generate_mipmaps_ = true;
    tex_data.max_anisotropy_   = 64.0f; // intentionally above typical 16x hardware cap
    tex_data.pixels_           = pixels;
    const auto tex_handle      = renderer_->create_texture(tex_data);
    EXPECT_NE(tex_handle.value_, 0u);
}

TEST_F(RHIRenderingTest, FrustumCullingSkipsOffscreenDrawsButPreservesShadowCasters) {
    const auto mesh         = renderer_->create_mesh(quad());
    const auto receiver_mat = renderer_->create_material({ .base_color_factor_ = { 1, 1, 1, 1 } });
    const auto glass_mat    = renderer_->create_material({
        .base_color_factor_ = { 0, 1, 0, 0.5f },
        .alpha_mode_        = render::AlphaMode::Blend,
    });

    // Camera at (0, 0, 2) looking at origin; ortho [-1, 1] x [-1, 1], near 0.5, far 4.0 (visible z in [-2, +1.5]).
    render::RenderData scene;
    scene.camera_.position_           = { 0, 0, 2 };
    scene.camera_.view_               = glm::lookAt(scene.camera_.position_, glm::vec3{ 0 }, glm::vec3{ 0, 1, 0 });
    scene.camera_.projection_         = glm::ortho(-1.0f, 1.0f, -1.0f, 1.0f, 0.5f, 4.0f);
    scene.environment_.ambient_color_ = { 0.1f, 0.1f, 0.1f };
    scene.environment_.clear_color_   = { 0, 0, 0, 1 };
    scene.directional_light_          = render::DirectionalLight{
        .direction_ = { 0, 0, -1 },
        .color_     = { 1, 1, 1 },
        .intensity_ = 1.0f,
        .shadow_    = {
            .enabled_          = true,
            .map_size_         = 256,
            .max_distance_     = 10.0f,
            .caster_extrusion_ = 10.0f,
            .depth_bias_       = 0.001f,
            .normal_bias_      = 0.5f,
        },
    };

    // 1. Visible receiver at z = 0 (inside both camera and light frustum).
    scene.meshes_.push_back({
        .mesh_            = mesh,
        .materials_       = { receiver_mat },
        .world_transform_ = glm::mat4{ 1 },
    });
    // 2. Shadow caster at z = +4 (BEHIND camera -> culled from GBuffer, but INSIDE light frustum -> casts shadow).
    scene.meshes_.push_back({
        .mesh_            = mesh,
        .materials_       = { receiver_mat },
        .world_transform_ = glm::translate(glm::mat4{ 1 }, { 0, 0, 4 }),
    });
    // 3. Far-away opaque mesh at x = 50 (outside both camera and light frustum).
    scene.meshes_.push_back({
        .mesh_            = mesh,
        .materials_       = { receiver_mat },
        .world_transform_ = glm::translate(glm::mat4{ 1 }, { 50, 0, 0 }),
    });
    // 4. Off-screen transparent mesh at x = -50 (culled from TransparentPass).
    scene.meshes_.push_back({
        .mesh_            = mesh,
        .materials_       = { glass_mat },
        .world_transform_ = glm::translate(glm::mat4{ 1 }, { -50, 0, 0 }),
    });
    // 5. One visible sprite + one off-screen sprite.
    scene.sprites_.push_back({
        .color_           = { 1, 1, 1, 0.0f }, // transparent alpha so receiver pixel stays readable
        .world_transform_ = glm::mat4{ 1 },
    });
    scene.sprites_.push_back({
        .color_           = { 1, 0, 0, 1 },
        .world_transform_ = glm::translate(glm::mat4{ 1 }, { 30, 0, 0 }),
    });

    render_frame(scene, target_->attachments());

    const auto stats = renderer_->last_stats();
    EXPECT_EQ(stats.meshes_submitted, 4u);
    EXPECT_EQ(stats.gbuffer_draws, 1u);
    EXPECT_EQ(stats.gbuffer_culled, 2u);
    EXPECT_EQ(stats.transparent_draws, 0u);
    EXPECT_EQ(stats.transparent_culled, 1u);
    EXPECT_GE(stats.shadow_draws, 2u);
    EXPECT_EQ(stats.shadow_culled, render::kShadowCascadeCount);
    EXPECT_EQ(stats.sprites_submitted, 2u);
    EXPECT_EQ(stats.sprites_drawn, 1u);
    EXPECT_EQ(stats.sprites_culled, 1u);

    // Off-camera caster at z = +4 must have cast shadow onto the receiver at z = 0,
    // keeping it near ambient rather than full direct-lit brightness (~255).
    const auto shadowed = pixel(64, 64);
    EXPECT_LT(shadowed[0], 140u);
}

TEST_F(RHIRenderingTest, CascadedShadowMapsShadowNearAndFarReceivers) {
    const auto mesh     = renderer_->create_mesh(quad());
    const auto white    = renderer_->create_material({ .base_color_factor_ = { 1, 1, 1, 1 } });

    render::RenderData scene;
    scene.camera_.position_           = { 0, 0, 0 };
    scene.camera_.view_               = glm::lookAt(glm::vec3{ 0, 0, 0 }, glm::vec3{ 0, 0, -1 }, glm::vec3{ 0, 1, 0 });
    scene.camera_.projection_         = glm::perspective(glm::radians(60.0f), 1.0f, 0.5f, 80.0f);
    scene.environment_.ambient_color_ = { 0.1f, 0.1f, 0.1f };
    scene.environment_.clear_color_   = { 0, 0, 0, 1 };
    scene.directional_light_          = render::DirectionalLight{
        .direction_ = { 0, 0, -1 },
        .color_     = { 1, 1, 1 },
        .intensity_ = 1.0f,
        .shadow_    = {
            .enabled_          = true,
            .map_size_         = 512,
            .max_distance_     = 60.0f,
            .cascade_lambda_   = 0.65f,
            .caster_extrusion_ = 20.0f,
            .depth_bias_       = 0.001f,
            .normal_bias_      = 1.0f,
        },
    };

    // Near receiver at z = -4 (left half, Cascade 0) with occluder in front of light at z = -2 (off-axis? No, straight +Z behind camera at z = +2).
    scene.meshes_.push_back({
        .mesh_            = mesh,
        .materials_       = { white },
        .world_transform_ = glm::translate(glm::mat4{ 1 }, { -1.2f, 0.0f, -4.0f }) *
                            glm::scale(glm::mat4{ 1 }, { 1.0f, 2.0f, 1.0f }),
    });
    scene.meshes_.push_back({
        .mesh_            = mesh,
        .materials_       = { white },
        .world_transform_ = glm::translate(glm::mat4{ 1 }, { -1.2f, 0.0f, 2.0f }) *
                            glm::scale(glm::mat4{ 1 }, { 1.2f, 2.2f, 1.0f }),
    });

    // Far receiver at z = -35 (right half, Cascade 2/3) with occluder behind camera at z = +2.
    scene.meshes_.push_back({
        .mesh_            = mesh,
        .materials_       = { white },
        .world_transform_ = glm::translate(glm::mat4{ 1 }, { 10.0f, 0.0f, -35.0f }) *
                            glm::scale(glm::mat4{ 1 }, { 10.0f, 15.0f, 1.0f }),
    });
    scene.meshes_.push_back({
        .mesh_            = mesh,
        .materials_       = { white },
        .world_transform_ = glm::translate(glm::mat4{ 1 }, { 10.0f, 0.0f, 2.0f }) *
                            glm::scale(glm::mat4{ 1 }, { 12.0f, 16.0f, 1.0f }),
    });

    // Render with shadows disabled to capture lit reference brightness.
    scene.directional_light_->shadow_.enabled_ = false;
    render_frame(scene, target_->attachments());
    const auto near_lit = pixel(32, 64);
    const auto far_lit  = pixel(96, 64);
    ASSERT_GT(near_lit[0], 140u);
    ASSERT_GT(far_lit[0], 140u);

    // Render with 4-cascade CSM enabled: both near (Cascade 0) and far (Cascade 2/3) must be shadowed.
    scene.directional_light_->shadow_.enabled_ = true;
    render_frame(scene, target_->attachments());
    const auto near_shadowed = pixel(32, 64);
    const auto far_shadowed  = pixel(96, 64);
    EXPECT_LT(near_shadowed[0], 60u);
    EXPECT_LT(far_shadowed[0], 60u);
}

TEST_F(RHIRenderingTest, PerSubMeshFrustumCullingCullsOffscreenSubMeshesIndependently) {
    render::MeshData multi = quad();
    const auto base_vertex = static_cast<std::uint32_t>(multi.vertices_.size());
    const auto offset_quad = quad();
    for (auto v : offset_quad.vertices_) {
        v.position.x += 50.0f;
        multi.vertices_.push_back(v);
    }
    for (const auto idx : offset_quad.indices_) {
        multi.indices_.push_back(base_vertex + idx);
    }
    multi.submeshes_ = {
        { .index_offset_ = 0, .index_count_ = 6, .material_slot_ = 0 },
        { .index_offset_ = 6, .index_count_ = 6, .material_slot_ = 0 },
    };

    const auto mesh = renderer_->create_mesh(multi);
    const auto mat  = renderer_->create_material({ .base_color_factor_ = { 0, 1, 0, 1 } });

    render::RenderData scene;
    scene.camera_.position_           = { 0, 0, 4 };
    scene.camera_.view_               = glm::lookAt(scene.camera_.position_, glm::vec3{ 0 }, glm::vec3{ 0, 1, 0 });
    scene.camera_.projection_         = glm::ortho(-2.0f, 2.0f, -2.0f, 2.0f, 0.1f, 10.0f);
    scene.environment_.ambient_color_ = { 1, 1, 1 };
    scene.environment_.clear_color_   = { 0, 0, 0, 1 };
    scene.meshes_.push_back({ .mesh_ = mesh, .materials_ = { mat } });

    render_frame(scene, target_->attachments());

    const auto stats = renderer_->last_stats();
    EXPECT_EQ(stats.meshes_submitted, 2u);
    EXPECT_EQ(stats.gbuffer_draws, 1u);
    EXPECT_EQ(stats.gbuffer_culled, 1u);
    EXPECT_EQ(pixel(64, 64), (Pixel{ 0, 255, 0, 255 }));
}

TEST_F(RHIRenderingTest, CompressedBc1TextureUploadsAndSamplesOnGpu) {
    // 4x4 BC1_RGBA_UNORM solid red block:
    // c0 = 0xF800 (RGB565 pure red), c1 = 0x0000 (black), indices = 0 (all texels pick c0).
    render::TextureData tex;
    tex.width_            = 4;
    tex.height_           = 4;
    tex.mip_levels_       = 1;
    tex.format_           = render::TextureFormat::BC1_RGBA_UNORM;
    tex.generate_mipmaps_ = false;
    tex.pixels_           = { 0x00, 0xF8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };

    const auto tex_handle = renderer_->create_texture(tex);
    const auto mesh       = renderer_->create_mesh(quad());
    const auto mat        = renderer_->create_material({
        .base_color_factor_  = { 1, 1, 1, 1 },
        .base_color_texture_ = tex_handle,
    });

    render::RenderData scene;
    scene.environment_.ambient_color_ = { 1, 1, 1 };
    scene.environment_.clear_color_   = { 0, 0, 0, 1 };
    scene.meshes_.push_back({ .mesh_ = mesh, .materials_ = { mat } });

    render_frame(scene, target_->attachments());
    EXPECT_EQ(pixel(64, 64), (Pixel{ 255, 0, 0, 255 }));
}

TEST_F(RHIRenderingTest, SpriteBatcherHandlesMultiTextureOverflowAndLargeBatchFlush) {
    // Create 20 distinct solid-color textures (> kMaxTextureSlots = 16) to force a mid-frame batch flush.
    std::vector<render::TextureHandle> textures;
    for (int i = 0; i < 20; ++i) {
        render::TextureData tex;
        tex.width_  = 1;
        tex.height_ = 1;
        const auto v = static_cast<std::uint8_t>((i + 1) * 12);
        tex.pixels_ = { v, static_cast<std::uint8_t>(255 - v), 128, 255 };
        textures.push_back(renderer_->create_texture(tex));
    }

    render::RenderData scene;
    scene.environment_.clear_color_   = { 0, 0, 0, 1 };
    scene.environment_.anti_aliasing_ = render::AntiAliasingMode::None;

    // 4500 sprites (> kMaxSpritesPerBatch = 4096) across all 20 textures, plus 2 overlapping sprites at center
    // with explicit sorting_order to verify painter's order is preserved across flushes.
    for (int i = 0; i < 4500; ++i) {
        const float x = -0.95f + 1.9f * static_cast<float>(i % 90) / 89.0f;
        const float y = -0.95f + 1.9f * static_cast<float>(i / 90) / 49.0f;
        scene.sprites_.push_back({
            .texture_         = textures[static_cast<std::size_t>(i % 20)],
            .sorting_order_   = 0,
            .world_transform_ = glm::translate(glm::mat4{ 1 }, { x, y, 0.0f }) *
                                glm::scale(glm::mat4{ 1 }, { 0.02f, 0.02f, 1.0f }),
        });
    }
    // Lower sorting order (red) drawn first, higher sorting order (green) drawn on top.
    scene.sprites_.push_back({
        .color_           = { 0, 1, 0, 1 },
        .sorting_order_   = 10,
        .world_transform_ = glm::scale(glm::mat4{ 1 }, { 0.25f, 0.25f, 1.0f }),
    });
    scene.sprites_.push_back({
        .color_           = { 1, 0, 0, 1 },
        .sorting_order_   = 5,
        .world_transform_ = glm::scale(glm::mat4{ 1 }, { 0.25f, 0.25f, 1.0f }),
    });

    render_frame(scene, target_->attachments());

    EXPECT_EQ(renderer_->last_stats().sprites_drawn, 4502u);
    EXPECT_EQ(pixel(64, 64), (Pixel{ 0, 255, 0, 255 }));
}
} // namespace
