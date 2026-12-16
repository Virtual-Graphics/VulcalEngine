#include "engine/gl_context.h"
#include "rhi/device.h"
#include "rhi/image.h"
#include "rhi/image_view.h"
#include "rhi/opengl/image.h"
#include "rhi/opengl/image_view.h"
#include "rhi/opengl/sampler.h"
#include "rhi/sampler.h"

#include <SDL3/SDL.h>
#include <array>
#include <cstdint>
#include <functional>
#include <glad/glad.h>
#include <gtest/gtest.h>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

namespace {
using namespace vulchovy::rhi;

GLuint texture(const Image& image) { return dynamic_cast<const gl::Image&>(image).native_texture(); }
GLuint texture(const ImageView& view) { return dynamic_cast<const gl::ImageView&>(view).native_texture(); }

GLint texture_parameter(GLuint name, GLenum parameter) {
    GLint value = 0;
    glGetTextureParameteriv(name, parameter, &value);
    return value;
}

GLint sampler_parameter(GLuint name, GLenum parameter) {
    GLint value = 0;
    glGetSamplerParameteriv(name, parameter, &value);
    return value;
}

std::vector<std::uint8_t> read_rgba(GLuint name, std::size_t size) {
    std::vector<std::uint8_t> pixels(size);
    glGetTextureImage(name, 0, GL_RGBA, GL_UNSIGNED_BYTE, static_cast<GLsizei>(size), pixels.data());
    return pixels;
}

class RHIResourcesTest : public testing::Test {
protected:
    void SetUp() override {
        engine::GLContext::prepare_attributes();
        window_ = SDL_CreateWindow("RHI resources test", 64, 64, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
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

    Device& device() const { return context_->device(); }

    static ImageDesc color_desc() {
        ImageDesc desc;
        desc.format     = ImageFormat::RGBA8UNorm;
        desc.extent     = { 8, 4, 1 };
        desc.mip_levels = 4;
        desc.usage      = ImageUsage::Sampled | ImageUsage::TransferDestination;
        return desc;
    }

    static ImageViewDesc view_desc(const ImageDesc& image) {
        ImageViewDesc desc;
        desc.format = image.format;
        return desc;
    }

    SDL_Window* window_ = nullptr;
    std::unique_ptr<engine::GLContext> context_;
};

TEST_F(RHIResourcesTest, AllocatesImmutableStorageWithTheRequestedFormatsAndMipSizes) {
    const std::array formats{
        std::pair{ ImageFormat::R8UNorm, GL_R8 }, std::pair{ ImageFormat::RG8UNorm, GL_RG8 },
        std::pair{ ImageFormat::RGBA8UNorm, GL_RGBA8 }, std::pair{ ImageFormat::RGBA8SRGB, GL_SRGB8_ALPHA8 },
        std::pair{ ImageFormat::R16Float, GL_R16F }, std::pair{ ImageFormat::RG16Float, GL_RG16F },
        std::pair{ ImageFormat::RGBA16Float, GL_RGBA16F }, std::pair{ ImageFormat::R32Float, GL_R32F },
        std::pair{ ImageFormat::RG32Float, GL_RG32F }, std::pair{ ImageFormat::RGBA32Float, GL_RGBA32F },
        std::pair{ ImageFormat::D24UNormS8UInt, GL_DEPTH24_STENCIL8 },
        std::pair{ ImageFormat::D32Float, GL_DEPTH_COMPONENT32F },
    };
    for (const auto& [format, internal_format]: formats) {
        SCOPED_TRACE(static_cast<int>(format));
        auto desc = color_desc();
        desc.format = format;
        ASSERT_TRUE(device().supports_image(desc));
        const auto image = device().create_image(desc);
        EXPECT_EQ(&image->device(), &device());
        EXPECT_EQ(texture_parameter(texture(*image), GL_TEXTURE_IMMUTABLE_FORMAT), GL_TRUE);
        EXPECT_EQ(texture_parameter(texture(*image), GL_TEXTURE_IMMUTABLE_LEVELS), 4);
        GLint width = 0, height = 0, actual_format = 0;
        glGetTextureLevelParameteriv(texture(*image), 1, GL_TEXTURE_WIDTH, &width);
        glGetTextureLevelParameteriv(texture(*image), 1, GL_TEXTURE_HEIGHT, &height);
        glGetTextureLevelParameteriv(texture(*image), 0, GL_TEXTURE_INTERNAL_FORMAT, &actual_format);
        EXPECT_EQ(width, 4);
        EXPECT_EQ(height, 2);
        EXPECT_EQ(actual_format, internal_format);
    }
}

TEST_F(RHIResourcesTest, ViewsAliasIndependentMipRangesAndKeepTheStorageAlive) {
    const auto desc = color_desc();
    auto image = device().create_image(desc);
    const auto storage_name = texture(*image);
    std::weak_ptr<Image> lifetime = image;
    std::array<std::uint8_t, 32> first_pixels;
    first_pixels.fill(17);
    const std::array<std::uint8_t, 8> second_pixels{ 1, 2, 3, 4, 5, 6, 7, 8 };
    device().upload_image(*image, { .mip_level = 1, .bytes = std::as_bytes(std::span{ first_pixels }) });
    device().upload_image(*image, { .mip_level = 2, .bytes = std::as_bytes(std::span{ second_pixels }) });
    auto view_spec = view_desc(desc);
    view_spec.range = { 1, 1, 0, 1 };
    auto first = device().create_image_view(image, view_spec);
    view_spec.range.base_mip_level = 2;
    auto second = device().create_image_view(image, view_spec);
    EXPECT_EQ(&first->image(), image.get());
    EXPECT_EQ(&first->device(), &device());
    EXPECT_NE(texture(*first), storage_name);
    EXPECT_NE(texture(*first), texture(*second));
    EXPECT_EQ(read_rgba(texture(*first), 32), (std::vector<std::uint8_t>(32, 17)));
    EXPECT_EQ(read_rgba(texture(*second), 8), (std::vector<std::uint8_t>{ 1, 2, 3, 4, 5, 6, 7, 8 }));
    first_pixels.fill(29);
    device().upload_image(*image, { .mip_level = 1, .bytes = std::as_bytes(std::span{ first_pixels }) });
    EXPECT_EQ(read_rgba(texture(*first), 32), (std::vector<std::uint8_t>(32, 29)));
    EXPECT_EQ(read_rgba(texture(*second), 8), (std::vector<std::uint8_t>{ 1, 2, 3, 4, 5, 6, 7, 8 }));
    image.reset();
    EXPECT_FALSE(lifetime.expired());
    EXPECT_EQ(read_rgba(texture(*first), 32), (std::vector<std::uint8_t>(32, 29)));
    first.reset();
    EXPECT_FALSE(lifetime.expired());
    second.reset();
    EXPECT_TRUE(lifetime.expired());
    EXPECT_EQ(glIsTexture(storage_name), GL_FALSE);
}

TEST_F(RHIResourcesTest, CreatesSampledStorageAndColorAttachmentViews) {
    auto desc = color_desc();
    desc.usage = desc.usage | ImageUsage::Storage | ImageUsage::ColorAttachment;
    const auto image = device().create_image(desc);
    for (const auto kind: { ImageViewUsage::Sampled, ImageViewUsage::Storage, ImageViewUsage::ColorAttachment }) {
        auto spec = view_desc(desc);
        spec.kind = kind;
        const auto view = device().create_image_view(image, spec);
        ASSERT_EQ(glIsTexture(texture(*view)), GL_TRUE);
        if (kind == ImageViewUsage::ColorAttachment) {
            GLuint framebuffer = 0;
            glCreateFramebuffers(1, &framebuffer);
            glNamedFramebufferTexture(framebuffer, GL_COLOR_ATTACHMENT0, texture(*view), 0);
            EXPECT_EQ(glCheckNamedFramebufferStatus(framebuffer, GL_FRAMEBUFFER), GL_FRAMEBUFFER_COMPLETE);
            glDeleteFramebuffers(1, &framebuffer);
        }
    }
}

TEST_F(RHIResourcesTest, CreatesDepthAndDepthStencilAttachmentViews) {
    for (const auto format: { ImageFormat::D32Float, ImageFormat::D24UNormS8UInt }) {
        auto desc = color_desc();
        desc.format = format;
        desc.usage = ImageUsage::Sampled | ImageUsage::DepthStencilAttachment;
        const auto image = device().create_image(desc);
        auto spec = view_desc(desc);
        spec.kind = ImageViewUsage::DepthStencilAttachment;
        spec.aspect = format == ImageFormat::D32Float ? ImageAspect::Depth : ImageAspect::DepthStencil;
        const auto view = device().create_image_view(image, spec);
        GLuint framebuffer = 0;
        glCreateFramebuffers(1, &framebuffer);
        glNamedFramebufferTexture(framebuffer, format == ImageFormat::D32Float ? GL_DEPTH_ATTACHMENT : GL_DEPTH_STENCIL_ATTACHMENT,
                                  texture(*view), 0);
        glNamedFramebufferDrawBuffer(framebuffer, GL_NONE);
        glNamedFramebufferReadBuffer(framebuffer, GL_NONE);
        EXPECT_EQ(glCheckNamedFramebufferStatus(framebuffer, GL_FRAMEBUFFER), GL_FRAMEBUFFER_COMPLETE);
        glDeleteFramebuffers(1, &framebuffer);
        spec.kind = ImageViewUsage::Sampled;
        spec.aspect = ImageAspect::Depth;
        const auto sampled = device().create_image_view(image, spec);
        if (format == ImageFormat::D24UNormS8UInt)
            EXPECT_EQ(texture_parameter(texture(*sampled), GL_DEPTH_STENCIL_TEXTURE_MODE), GL_DEPTH_COMPONENT);
        for (const auto unsupported: { ImageAspect::Color, ImageAspect::Stencil, ImageAspect::DepthStencil }) {
            spec.aspect = unsupported;
            EXPECT_THROW(device().create_image_view(image, spec), std::invalid_argument);
        }
    }
}

TEST_F(RHIResourcesTest, RejectsUnsupportedImageDescriptorsBeforeAllocating) {
    const std::vector<std::function<void(ImageDesc&)>> invalid{
        [](auto& d) { d.dimension = ImageDimension::D1; }, [](auto& d) { d.dimension = ImageDimension::D3; },
        [](auto& d) { d.extent.width = 0; }, [](auto& d) { d.extent.height = 0; },
        [](auto& d) { d.extent.depth = 0; }, [](auto& d) { d.extent.depth = 2; },
        [](auto& d) { d.array_layers = 0; },
        [max_layers = device().limits().max_array_texture_layers](auto& d) { d.array_layers = max_layers + 1; },
        [](auto& d) { d.samples = 0; }, [](auto& d) { d.samples = 2; },
        [](auto& d) { d.cube_compatible = true; },
        [](auto& d) { d.mip_levels = 0; }, [](auto& d) { d.mip_levels = 5; },
        [](auto& d) { d.usage = ImageUsage{}; },
        [](auto& d) { d.usage = static_cast<ImageUsage>(1u << 30); },
        [](auto& d) { d.format = static_cast<ImageFormat>(999); },
        [](auto& d) { d.format = ImageFormat::RGBA8SRGB; d.usage = ImageUsage::Storage; },
        [](auto& d) { d.format = ImageFormat::D32Float; d.usage = ImageUsage::ColorAttachment; },
        [](auto& d) { d.usage = ImageUsage::DepthStencilAttachment; },
    };
    for (std::size_t index = 0; index < invalid.size(); ++index) {
        SCOPED_TRACE(index);
        auto desc = color_desc();
        invalid[index](desc);
        EXPECT_FALSE(device().supports_image(desc));
        EXPECT_THROW(device().create_image(desc), std::invalid_argument);
    }
    auto oversized = color_desc();
    oversized.extent.width = device().limits().max_texture_size + 1;
    EXPECT_FALSE(device().supports_image(oversized));
    EXPECT_THROW(device().create_image(oversized), std::invalid_argument);
}

TEST_F(RHIResourcesTest, RejectsViewRangesTypesFormatsAspectsAndMissingUsage) {
    const auto desc = color_desc();
    const auto image = device().create_image(desc);
    const std::vector<std::function<void(ImageViewDesc&)>> invalid{
        [](auto& d) { d.range.base_mip_level = 4; }, [](auto& d) { d.range.mip_level_count = 0; },
        [](auto& d) { d.range = { 3, 2, 0, 1 }; },
        [](auto& d) { d.range.base_mip_level = std::numeric_limits<std::uint32_t>::max(); },
        [](auto& d) { d.range = { 1, std::numeric_limits<std::uint32_t>::max(), 0, 1 }; },
        [](auto& d) { d.range.base_array_layer = 1; }, [](auto& d) { d.range.array_layer_count = 0; },
        [](auto& d) { d.range.array_layer_count = 2; }, [](auto& d) { d.type = ImageViewType::D3; },
        [](auto& d) { d.type = ImageViewType::Cube; }, [](auto& d) { d.format = ImageFormat::RGBA8SRGB; },
        [](auto& d) { d.aspect = ImageAspect::Depth; }, [](auto& d) { d.aspect = ImageAspect::Stencil; },
        [](auto& d) { d.kind = ImageViewUsage::Storage; }, [](auto& d) { d.kind = ImageViewUsage::ColorAttachment; },
        [](auto& d) { d.kind = ImageViewUsage::DepthStencilAttachment; },
    };
    for (std::size_t index = 0; index < invalid.size(); ++index) {
        SCOPED_TRACE(index);
        auto spec = view_desc(desc);
        invalid[index](spec);
        EXPECT_THROW(device().create_image_view(image, spec), std::invalid_argument);
    }
    EXPECT_THROW(device().create_image_view({}, view_desc(desc)), std::invalid_argument);
}

TEST_F(RHIResourcesTest, UploadsOddWidthR8AndPaddedRowsWhileRestoringUnpackState) {
    auto desc = color_desc();
    desc.extent = { 3, 2, 1 };
    desc.mip_levels = 1;
    desc.format = ImageFormat::R8UNorm;
    const auto red = device().create_image(desc);
    desc.format = ImageFormat::RGBA8UNorm;
    const auto rgba = device().create_image(desc);
    const std::array<std::uint8_t, 6> red_pixels{ 1, 2, 3, 4, 5, 6 };
    const std::array<std::uint8_t, 28> padded{
        1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 99, 99, 99, 99,
        13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24,
    };
    const std::array<std::pair<GLenum, GLint>, 8> unpack{
        std::pair{ GL_UNPACK_ALIGNMENT, 8 }, std::pair{ GL_UNPACK_ROW_LENGTH, 7 },
        std::pair{ GL_UNPACK_IMAGE_HEIGHT, 8 }, std::pair{ GL_UNPACK_SKIP_PIXELS, 1 },
        std::pair{ GL_UNPACK_SKIP_ROWS, 1 }, std::pair{ GL_UNPACK_SKIP_IMAGES, 1 },
        std::pair{ GL_UNPACK_SWAP_BYTES, GL_TRUE }, std::pair{ GL_UNPACK_LSB_FIRST, GL_TRUE },
    };
    GLuint pbo = 0;
    glCreateBuffers(1, &pbo);
    glNamedBufferData(pbo, 256, nullptr, GL_STATIC_DRAW);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, pbo);
    for (const auto& [name, value]: unpack) glPixelStorei(name, value);
    EXPECT_NO_THROW(device().upload_image(*red, { .bytes = std::as_bytes(std::span{ red_pixels }) }));
    EXPECT_NO_THROW(device().upload_image(*rgba, { .bytes = std::as_bytes(std::span{ padded }), .row_pitch_bytes = 16 }));
    GLint bound = 0;
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &bound);
    EXPECT_EQ(bound, static_cast<GLint>(pbo));
    for (const auto& [name, value]: unpack) {
        GLint actual = 0;
        glGetIntegerv(name, &actual);
        EXPECT_EQ(actual, value) << name;
        glPixelStorei(name, name == GL_UNPACK_ALIGNMENT ? 4 : 0);
    }
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glDeleteBuffers(1, &pbo);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    std::array<std::uint8_t, 6> actual_red{};
    glGetTextureImage(texture(*red), 0, GL_RED, GL_UNSIGNED_BYTE, 6, actual_red.data());
    EXPECT_EQ(actual_red, red_pixels);
    EXPECT_EQ(read_rgba(texture(*rgba), 24), (std::vector<std::uint8_t>{
        1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24 }));
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
}

TEST_F(RHIResourcesTest, RejectsShortUploadsInvalidPitchSubresourcesAndMissingTransferUsage) {
    auto desc = color_desc();
    desc.extent = { 3, 2, 1 };
    desc.mip_levels = 1;
    const auto image = device().create_image(desc);
    const std::array<std::byte, 28> data{};
    EXPECT_THROW(device().upload_image(*image, { .bytes = std::span{ data }.first(23) }), std::invalid_argument);
    EXPECT_THROW(device().upload_image(*image, { .bytes = std::span{ data }.first(27), .row_pitch_bytes = 16 }), std::invalid_argument);
    EXPECT_THROW(device().upload_image(*image, { .bytes = data, .row_pitch_bytes = 8 }), std::invalid_argument);
    EXPECT_THROW(device().upload_image(*image, { .bytes = data, .row_pitch_bytes = 13 }), std::invalid_argument);
    EXPECT_THROW(device().upload_image(*image, { .mip_level = 1, .bytes = data }), std::invalid_argument);
    EXPECT_THROW(device().upload_image(*image, { .array_layer = 1, .bytes = data }), std::invalid_argument);
    desc.usage = ImageUsage::Sampled;
    const auto sampled_only = device().create_image(desc);
    EXPECT_THROW(device().upload_image(*sampled_only, { .bytes = data }), std::invalid_argument);
}

class ForeignImage final : public Image {
public:
    ForeignImage(const Device& owner, ImageDesc desc) : owner_(owner), desc_(std::move(desc)) {}
    const ImageDesc& desc() const noexcept override { return desc_; }
    const Device& device() const noexcept override { return owner_; }

private:
    const Device& owner_;
    ImageDesc desc_;
};

TEST_F(RHIResourcesTest, RejectsForeignBackendResourcesBeforeTouchingOpenGL) {
    auto image = std::make_shared<ForeignImage>(device(), color_desc());
    const std::array<std::byte, 128> pixels{};
    EXPECT_THROW(device().create_image_view(image, view_desc(image->desc())), std::invalid_argument);
    EXPECT_THROW(device().upload_image(*image, { .bytes = pixels }), std::invalid_argument);
}

TEST_F(RHIResourcesTest, SamplersApplyIndependentMinificationMagnificationAndMipFilters) {
    const std::array mappings{
        std::pair{ std::pair{ Filter::Nearest, MipmapFilter::Nearest }, GL_NEAREST_MIPMAP_NEAREST },
        std::pair{ std::pair{ Filter::Nearest, MipmapFilter::Linear }, GL_NEAREST_MIPMAP_LINEAR },
        std::pair{ std::pair{ Filter::Linear, MipmapFilter::Nearest }, GL_LINEAR_MIPMAP_NEAREST },
        std::pair{ std::pair{ Filter::Linear, MipmapFilter::Linear }, GL_LINEAR_MIPMAP_LINEAR },
    };
    for (const auto& [filters, expected]: mappings) {
        SamplerDesc desc;
        desc.min_filter = filters.first;
        desc.mip_filter = filters.second;
        desc.mag_filter = Filter::Nearest;
        const auto sampler = device().create_sampler(desc);
        const auto name = dynamic_cast<const gl::Sampler&>(*sampler).native_sampler();
        EXPECT_EQ(sampler_parameter(name, GL_TEXTURE_MIN_FILTER), expected);
        EXPECT_EQ(sampler_parameter(name, GL_TEXTURE_MAG_FILTER), GL_NEAREST);
        EXPECT_EQ(sampler_parameter(name, GL_TEXTURE_COMPARE_MODE), GL_NONE);
    }
}

TEST_F(RHIResourcesTest, SamplersApplyAddressModesComparisonBorderAndLod) {
    SamplerDesc desc;
    desc.address_u = AddressMode::MirroredRepeat;
    desc.address_v = AddressMode::ClampToEdge;
    desc.address_w = AddressMode::ClampToBorder;
    desc.compare = CompareOp::LessEqual;
    desc.border_color = BorderColor::OpaqueWhite;
    desc.min_lod = 1.0f;
    desc.max_lod = 3.0f;
    desc.lod_bias = 0.5f;
    const auto sampler = device().create_sampler(desc);
    const auto name = dynamic_cast<const gl::Sampler&>(*sampler).native_sampler();
    EXPECT_EQ(sampler_parameter(name, GL_TEXTURE_MAG_FILTER), GL_LINEAR);
    EXPECT_EQ(sampler_parameter(name, GL_TEXTURE_WRAP_S), GL_MIRRORED_REPEAT);
    EXPECT_EQ(sampler_parameter(name, GL_TEXTURE_WRAP_T), GL_CLAMP_TO_EDGE);
    EXPECT_EQ(sampler_parameter(name, GL_TEXTURE_WRAP_R), GL_CLAMP_TO_BORDER);
    EXPECT_EQ(sampler_parameter(name, GL_TEXTURE_COMPARE_MODE), GL_COMPARE_REF_TO_TEXTURE);
    EXPECT_EQ(sampler_parameter(name, GL_TEXTURE_COMPARE_FUNC), GL_LEQUAL);
    std::array<float, 4> border{};
    glGetSamplerParameterfv(name, GL_TEXTURE_BORDER_COLOR, border.data());
    EXPECT_EQ(border, (std::array<float, 4>{ 1, 1, 1, 1 }));
    for (const auto& [parameter, expected]: std::array{
             std::pair{ GL_TEXTURE_MIN_LOD, 1.0f }, std::pair{ GL_TEXTURE_MAX_LOD, 3.0f },
             std::pair{ GL_TEXTURE_LOD_BIAS, 0.5f }, std::pair{ GL_TEXTURE_MAX_ANISOTROPY, 1.0f } }) {
        float value = 0;
        glGetSamplerParameterfv(name, parameter, &value);
        EXPECT_FLOAT_EQ(value, expected);
    }
}

TEST_F(RHIResourcesTest, RejectsInvalidSamplerDescriptors) {
    const std::vector<std::function<void(SamplerDesc&)>> invalid{
        [](auto& d) { d.min_lod = 2; d.max_lod = 1; },
        [](auto& d) { d.max_lod = std::numeric_limits<float>::infinity(); },
        [](auto& d) { d.lod_bias = std::numeric_limits<float>::quiet_NaN(); },
        [](auto& d) { d.max_anisotropy = 0; },
        [](auto& d) { d.max_anisotropy = std::numeric_limits<float>::quiet_NaN(); },
        [](auto& d) { d.min_filter = static_cast<Filter>(999); },
        [](auto& d) { d.mag_filter = static_cast<Filter>(999); },
        [](auto& d) { d.mip_filter = static_cast<MipmapFilter>(999); },
        [](auto& d) { d.address_u = static_cast<AddressMode>(999); },
        [](auto& d) { d.compare = static_cast<CompareOp>(999); },
        [](auto& d) { d.border_color = static_cast<BorderColor>(999); },
    };
    for (std::size_t index = 0; index < invalid.size(); ++index) {
        SCOPED_TRACE(index);
        SamplerDesc desc;
        invalid[index](desc);
        EXPECT_THROW(device().create_sampler(desc), std::invalid_argument);
    }
    float maximum = 0;
    glGetFloatv(GL_MAX_TEXTURE_LOD_BIAS, &maximum);
    SamplerDesc excessive_bias;
    excessive_bias.lod_bias = maximum + 1;
    EXPECT_THROW(device().create_sampler(excessive_bias), std::invalid_argument);
    glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY, &maximum);
    SamplerDesc excessive_anisotropy;
    excessive_anisotropy.max_anisotropy = maximum + 1;
    EXPECT_THROW(device().create_sampler(excessive_anisotropy), std::invalid_argument);
}

TEST_F(RHIResourcesTest, DepthOnlyRenderingClearsSampledStorageOnlyOnSubmit) {
    auto image = device().create_image({ .format = ImageFormat::D32Float, .extent = { 4, 2, 1 },
                                        .usage = ImageUsage::DepthStencilAttachment | ImageUsage::Sampled });
    auto attachment = device().create_image_view(image, { .kind = ImageViewUsage::DepthStencilAttachment,
                                                          .format = ImageFormat::D32Float, .aspect = ImageAspect::Depth });
    const auto sampled = device().create_image_view(std::move(image), { .format = ImageFormat::D32Float,
                                                                        .aspect = ImageAspect::Depth });
    const auto record_clear = [&](float value) {
        auto commands = device().create_command_buffer();
        commands->begin();
        commands->begin_rendering({ .width = 4, .height = 2,
                                    .depth = RenderingAttachment<DepthAttachmentOps>{
                                        attachment, { .load = LoadOp::Clear, .clear = value } } });
        commands->end_rendering();
        commands->end();
        return commands;
    };
    const auto expect_depth = [&](float expected) {
        std::array<float, 8> depth{};
        glGetTextureImage(texture(*sampled), 0, GL_DEPTH_COMPONENT, GL_FLOAT,
                          static_cast<GLsizei>(sizeof(depth)), depth.data());
        for (const auto value: depth) EXPECT_FLOAT_EQ(value, expected);
    };

    device().submit(*record_clear(0.75f));
    auto commands = record_clear(0.25f);
    expect_depth(0.75f);
    device().submit(*commands);
    expect_depth(0.25f);
    EXPECT_THROW(device().submit(*commands), std::logic_error);
}

TEST_F(RHIResourcesTest, RenderingCommandsRetainViewsAndValidateScopes) {
    auto image = device().create_image({ .extent = { 2, 1, 1 }, .usage = ImageUsage::ColorAttachment | ImageUsage::Sampled });
    auto view = device().create_image_view(image, { .kind = ImageViewUsage::ColorAttachment });
    auto sampled = device().create_image_view(std::move(image), {});
    std::weak_ptr<ImageView> lifetime = view;
    RenderingInfo info{ .width = 2, .height = 1,
                         .colors = { RenderingAttachment<ColorAttachmentOps>{ view, { .load = LoadOp::Clear, .clear = { 1, 0, 0, 1 } } } } };
    auto commands = device().create_command_buffer();
    EXPECT_THROW(device().submit(*commands), std::logic_error);
    EXPECT_THROW(commands->begin_rendering(info), std::logic_error);
    commands->begin();
    EXPECT_THROW(commands->end_rendering(), std::logic_error);
    EXPECT_THROW(commands->begin_rendering({ .width = 2, .height = 1 }), std::invalid_argument);
    {
        auto wrong_extent = info;
        wrong_extent.width = 1;
        EXPECT_THROW(commands->begin_rendering(wrong_extent), std::invalid_argument);
    }
    auto wrong_view = info;
    wrong_view.colors[0].view = sampled;
    EXPECT_THROW(commands->begin_rendering(wrong_view), std::invalid_argument);
    commands->begin_rendering(std::move(info));
    view.reset();
    EXPECT_FALSE(lifetime.expired());
    EXPECT_THROW(commands->end(), std::logic_error);
    commands->end_rendering();
    commands->end();
    device().submit(*commands);
    EXPECT_TRUE(lifetime.expired());
    EXPECT_EQ(read_rgba(texture(*sampled), 8), (std::vector<std::uint8_t>{ 255, 0, 0, 255, 255, 0, 0, 255 }));
}

TEST_F(RHIResourcesTest, HostVisibleBuffersArePersistentlyMappedAndDeviceLocalOnesAreNot) {
    auto device_local = device().create_buffer({ .size_bytes = 64, .usage = BufferUsage::Uniform });
    EXPECT_TRUE(device_local->mapped().empty());

    auto host_visible = device().create_buffer({ .size_bytes = 64, .usage = BufferUsage::Uniform,
                                                 .memory = BufferMemory::HostVisible });
    const auto mapping = host_visible->mapped();
    ASSERT_EQ(mapping.size(), 64u);
    mapping[0] = std::byte{ 7 };
    EXPECT_EQ(host_visible->mapped().data(), mapping.data());

    const std::array<std::byte, 4> bytes{ std::byte{ 1 }, std::byte{ 2 }, std::byte{ 3 }, std::byte{ 4 } };
    device().upload_buffer(*host_visible, bytes, 8);
    EXPECT_EQ(mapping[8], std::byte{ 1 });
    EXPECT_EQ(mapping[11], std::byte{ 4 });
    EXPECT_THROW(device().upload_buffer(*host_visible, bytes, 62), std::invalid_argument);
}

TEST_F(RHIResourcesTest, UniformBindingsRejectOffsetsBelowTheDeviceAlignment) {
    const auto alignment = device().limits().uniform_buffer_offset_alignment;
    ASSERT_GT(alignment, 0u);
    EXPECT_EQ(alignment & (alignment - 1), 0u);

    auto image = device().create_image({ .extent = { 2, 1, 1 }, .usage = ImageUsage::ColorAttachment });
    auto view = device().create_image_view(std::move(image), { .kind = ImageViewUsage::ColorAttachment });
    auto uniforms = device().create_buffer({ .size_bytes = alignment * 2, .usage = BufferUsage::Uniform,
                                             .memory = BufferMemory::HostVisible });
    auto commands = device().create_command_buffer();
    commands->begin();
    commands->begin_rendering({ .width = 2, .height = 1,
                                .colors = { RenderingAttachment<ColorAttachmentOps>{ view, {} } } });
    if (alignment > 1) EXPECT_THROW(commands->bind_uniform_buffer(0, *uniforms, 1, 16), std::invalid_argument);
    commands->bind_uniform_buffer(0, *uniforms, alignment, 16);
    commands->end_rendering();
    commands->end();
    device().submit(*commands);
}

TEST_F(RHIResourcesTest, FencesSignalSubmittedWorkAndRejectResubmissionWhilePending) {
    auto fence = device().create_fence();
    device().wait(*fence);  // 从未提交过：立即返回

    const auto record_empty = [&] {
        auto commands = device().create_command_buffer();
        commands->begin();
        commands->end();
        return commands;
    };
    device().submit(*record_empty(), fence.get());
    EXPECT_THROW(device().submit(*record_empty(), fence.get()), std::logic_error);
    device().wait(*fence);
    device().wait(*fence);  // 已等待过：不再处于 pending
    device().submit(*record_empty(), fence.get());
    device().wait(*fence);
}
} // namespace
