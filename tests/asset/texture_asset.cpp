#include "asset/res/texture_asset.h"
#include "base/uuid.h"
#include "resource/directory_provider.h"

#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>

namespace {

class TemporaryDirectory {
public:
    TemporaryDirectory() {
        path_ = std::filesystem::temp_directory_path() / ("vulcal_texture_asset_" + base::UUID::generate().to_string());
        std::filesystem::create_directories(path_);
    }

    ~TemporaryDirectory() { std::filesystem::remove_all(path_); }

    const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_;
};

vulchovy::render::TextureData test_texture(std::uint8_t first_red = 255) {
    vulchovy::render::TextureData texture;
    texture.width_  = 2;
    texture.height_ = 1;
    texture.format_ = vulchovy::render::TextureFormat::RGBA8_SRGB;
    texture.pixels_ = { first_red, 0, 0, 255, 0, 255, 0, 128 };
    return texture;
}

} // namespace

TEST(TextureAsset, WritesReadableTextureWithoutAssetPipeline) {
    TemporaryDirectory directory;
    const auto path    = directory.path() / "texture.vtex";
    const auto texture = test_texture();

    vulcal::asset::TextureAsset::write(path, texture);
    const auto loaded = vulcal::asset::TextureAsset::read(path);

    EXPECT_EQ(loaded.width_, 2u);
    EXPECT_EQ(loaded.height_, 1u);
    EXPECT_EQ(loaded.format_, vulchovy::render::TextureFormat::RGBA8_SRGB);
    EXPECT_EQ(loaded.generate_mipmaps_, texture.generate_mipmaps_);
    EXPECT_FLOAT_EQ(loaded.max_anisotropy_, texture.max_anisotropy_);
    EXPECT_EQ(loaded.pixels_, texture.pixels_);
}

TEST(TextureAsset, RoundTripsSamplerMipmapAndAnisotropySettings) {
    TemporaryDirectory directory;
    const auto path = directory.path() / "sampler.vtex";
    auto texture              = test_texture();
    texture.wrap_u_           = vulchovy::render::TextureWrap::Repeat;
    texture.wrap_v_           = vulchovy::render::TextureWrap::MirroredRepeat;
    texture.min_filter_       = vulchovy::render::TextureFilter::Nearest;
    texture.mag_filter_       = vulchovy::render::TextureFilter::Linear;
    texture.generate_mipmaps_ = false;
    texture.max_anisotropy_   = 8.0f;

    vulcal::asset::TextureAsset::write(path, texture);
    const auto loaded = vulcal::asset::TextureAsset::read(path);
    EXPECT_EQ(loaded.wrap_u_, vulchovy::render::TextureWrap::Repeat);
    EXPECT_EQ(loaded.wrap_v_, vulchovy::render::TextureWrap::MirroredRepeat);
    EXPECT_EQ(loaded.min_filter_, vulchovy::render::TextureFilter::Nearest);
    EXPECT_EQ(loaded.mag_filter_, vulchovy::render::TextureFilter::Linear);
    EXPECT_FALSE(loaded.generate_mipmaps_);
    EXPECT_FLOAT_EQ(loaded.max_anisotropy_, 8.0f);

    texture.max_anisotropy_ = 0.5f;
    EXPECT_THROW(vulcal::asset::TextureAsset::write(path, texture), std::invalid_argument);
}

TEST(TextureAsset, ReadsTextureFromProviderBytes) {
    TemporaryDirectory directory;
    const auto path = directory.path() / "texture.vtex";
    vulcal::asset::TextureAsset::write(path, test_texture());
    const vulcal::resource::DirectoryProvider resources(directory.path());

    const auto bytes = resources.read_binary("texture.vtex");
    const auto loaded = vulcal::asset::TextureAsset::read(bytes);
    EXPECT_EQ(loaded.pixels_, test_texture().pixels_);
}

TEST(TextureAsset, RejectsInvalidPixelDataBeforeOverwritingFile) {
    TemporaryDirectory directory;
    const auto path = directory.path() / "texture.vtex";
    vulcal::asset::TextureAsset::write(path, test_texture());

    auto invalid = test_texture();
    invalid.pixels_.pop_back();
    EXPECT_THROW(vulcal::asset::TextureAsset::write(path, invalid), std::invalid_argument);

    const auto loaded = vulcal::asset::TextureAsset::read(path);
    EXPECT_EQ(loaded.pixels_.size(), 8u);
}

TEST(TextureAsset, RejectsCorruptCookedTexture) {
    TemporaryDirectory directory;
    const auto path = directory.path() / "texture.vtex";
    {
        std::ofstream output(path, std::ios::binary);
        output << "invalid";
    }

    EXPECT_THROW(vulcal::asset::TextureAsset::read(path), std::runtime_error);
}

TEST(TextureAsset, RejectsTruncatedPixels) {
    TemporaryDirectory directory;
    const auto path = directory.path() / "texture.vtex";
    vulcal::asset::TextureAsset::write(path, test_texture());

    const auto original_size = std::filesystem::file_size(path);
    std::filesystem::resize_file(path, original_size - 1);

    EXPECT_THROW(vulcal::asset::TextureAsset::read(path), std::runtime_error);
}

TEST(TextureAsset, RoundTripsCompressedMultiMipTexture) {
    TemporaryDirectory directory;
    const auto path = directory.path() / "compressed.vtex";

    // 8x8 BC7_RGBA_SRGB with 3 mips: 8x8 (4 blocks = 64B) + 4x4 (1 block = 16B) + 2x2 (1 block = 16B) = 96B.
    vulchovy::render::TextureData tex;
    tex.width_            = 8;
    tex.height_           = 8;
    tex.mip_levels_       = 3;
    tex.format_           = vulchovy::render::TextureFormat::BC7_RGBA_SRGB;
    tex.generate_mipmaps_ = false;
    tex.pixels_.assign(96u, 0xABu);

    vulcal::asset::TextureAsset::write(path, tex);
    const auto loaded = vulcal::asset::TextureAsset::read(path);
    EXPECT_EQ(loaded.width_, 8u);
    EXPECT_EQ(loaded.height_, 8u);
    EXPECT_EQ(loaded.mip_levels_, 3u);
    EXPECT_EQ(loaded.format_, vulchovy::render::TextureFormat::BC7_RGBA_SRGB);
    EXPECT_FALSE(loaded.generate_mipmaps_);
    EXPECT_EQ(loaded.pixels_, tex.pixels_);

    // Truncated mip chain must be rejected.
    tex.pixels_.pop_back();
    EXPECT_THROW(vulcal::asset::TextureAsset::write(path, tex), std::invalid_argument);
}
