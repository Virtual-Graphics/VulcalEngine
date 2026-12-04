#include "engine/gl_context.h"
#include "render/renderer.h"
#include "rhi/device.h"
#include "rhi/render_target.h"

#include <SDL3/SDL.h>
#include <array>
#include <cstdint>
#include <glad/glad.h>
#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>
#include <memory>

namespace {
namespace render = vulchovy::render;
using Pixel = std::array<std::uint8_t, 4>;

class RHIRenderingTest : public testing::Test {
protected:
    void SetUp() override {
        engine::GLContext::prepare_attributes();
        window_ = SDL_CreateWindow("RHI rendering test", 128, 128, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
        ASSERT_NE(window_, nullptr) << SDL_GetError();
        context_  = std::make_unique<engine::GLContext>(window_);
        renderer_ = std::make_unique<render::Renderer>(context_->device());
        target_   = context_->device().create_render_target({ .width = 128, .height = 128 });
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
        target_->bind();
        Pixel value{};
        glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, value.data());
        return value;
    }

    static render::MeshData quad() {
        render::MeshData mesh;
        mesh.vertices_ = {
            { { -1, -1, 0 }, { 0, 0, 1 } }, { { 1, -1, 0 }, { 0, 0, 1 } },
            { { 1, 1, 0 }, { 0, 0, 1 } }, { { -1, 1, 0 }, { 0, 0, 1 } },
        };
        mesh.indices_ = { 0, 1, 2, 2, 3, 0 };
        return mesh;
    }

    SDL_Window* window_ = nullptr;
    std::unique_ptr<engine::GLContext> context_;
    std::unique_ptr<render::Renderer> renderer_;
    std::unique_ptr<vulchovy::rhi::RenderTarget> target_;
};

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
    render::RenderItem uploaded;
    uploaded.kind_ = render::RenderItemKind::Sprite;
    uploaded.world_transform_ = glm::translate(glm::mat4{ 1 }, { -0.5f, 0, 0 })
                                * glm::scale(glm::mat4{ 1 }, { 1, 2, 1 });
    uploaded.sprite_.texture_ = texture;
    auto fallback = uploaded;
    fallback.world_transform_ = glm::translate(glm::mat4{ 1 }, { 0.5f, 0, 0 })
                                * glm::scale(glm::mat4{ 1 }, { 1, 2, 1 });
    fallback.sprite_.texture_ = {};
    data.items_ = { uploaded, fallback };
    renderer_->render(data, target_.get());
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
    const auto material = renderer_->create_material({ .diffuse_ = { 1, 1, 1 }, .specular_ = { 0, 0, 0 } });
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
    light.shadow_.extent_      = 2;
    light.shadow_.near_        = 0.1f;
    light.shadow_.far_         = 10;
    light.shadow_.normal_bias_ = 0;
    data.items_.push_back({ .mesh_ = mesh, .material_ = material });
    data.items_.push_back({ .mesh_            = mesh,
                           .material_        = material,
                           .world_transform_ = glm::translate(glm::mat4{ 1 }, { 0, 0, 0.5f })
                                               * glm::scale(glm::mat4{ 1 }, { 0.2f, 0.2f, 1 }) });
    // The camera sees the occluder at x=0. Light rays cast its shadow at x=0.5.
    // Both sampled points lie on the receiver and away from every polygon edge.
    renderer_->render(data, target_.get());
    const auto unshadowed = pixel(96, 64);
    EXPECT_EQ(pixel(24, 64), unshadowed);
    ASSERT_GT(unshadowed[0], 32);
    const Pixel ambient_only{ 32, 32, 32, 255 }; // round(0.125 * 255)
    for (const auto size: { 128u, 256u }) {
        SCOPED_TRACE(size);
        light.shadow_.enabled_  = true;
        light.shadow_.map_size_ = size;
        renderer_->render(data, target_.get());
        EXPECT_EQ(pixel(96, 64), ambient_only);
        EXPECT_EQ(pixel(24, 64), unshadowed);
    }
    light.shadow_.enabled_ = false;
    renderer_->render(data, target_.get());
    EXPECT_EQ(pixel(96, 64), unshadowed);
    EXPECT_EQ(pixel(24, 64), unshadowed);
}
} // namespace
