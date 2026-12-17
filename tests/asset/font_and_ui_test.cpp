#include "asset/res/font_asset.h"
#include "scene/components.h"
#include "scene/scene.h"
#include "scene/scene_serializer.h"
#include "scene/text_layout.h"

#include <filesystem>
#include <gtest/gtest.h>

namespace {

vulcal::asset::FontData make_synthetic_font() {
    vulcal::asset::FontData font;
    font.mode_        = vulcal::asset::FontAtlasMode::BitmapRGBA;
    font.px_range_    = 4.0f;
    font.line_height_ = 1.2f;
    font.ascender_    = 0.8f;
    font.descender_   = -0.2f;

    font.atlas_texture_.width_            = 4;
    font.atlas_texture_.height_           = 4;
    font.atlas_texture_.mip_levels_       = 1;
    font.atlas_texture_.format_           = vulchovy::render::TextureFormat::RGBA8_UNORM;
    font.atlas_texture_.generate_mipmaps_ = true;
    font.atlas_texture_.pixels_.assign(4u * 4u * 4u, 255u);

    font.glyphs_['A'] = vulcal::asset::GlyphMetrics{
        .codepoint_    = 'A',
        .advance_      = 0.6f,
        .plane_bounds_ = { 0.05f, 0.0f, 0.55f, 0.7f },
        .atlas_bounds_ = { 0.0f, 0.0f, 0.5f, 0.5f },
    };
    font.glyphs_['?'] = vulcal::asset::GlyphMetrics{
        .codepoint_    = '?',
        .advance_      = 0.5f,
        .plane_bounds_ = { 0.05f, 0.0f, 0.45f, 0.7f },
        .atlas_bounds_ = { 0.5f, 0.0f, 1.0f, 0.5f },
    };
    return font;
}

} // namespace

TEST(FontAssetTest, WriteAndReadRoundtrip) {
    const auto temp_dir = std::filesystem::current_path() / "_vulcal_font_test_tmp";
    std::filesystem::create_directories(temp_dir);
    const auto file_path = temp_dir / "test.vfont";

    const auto original = make_synthetic_font();
    vulcal::asset::FontAsset::write(file_path, original);
    const auto loaded = vulcal::asset::FontAsset::read(file_path);

    EXPECT_EQ(loaded.mode_, original.mode_);
    EXPECT_FLOAT_EQ(loaded.px_range_, original.px_range_);
    EXPECT_FLOAT_EQ(loaded.line_height_, original.line_height_);
    EXPECT_FLOAT_EQ(loaded.ascender_, original.ascender_);
    EXPECT_FLOAT_EQ(loaded.descender_, original.descender_);
    EXPECT_EQ(loaded.atlas_texture_.width_, 4u);
    EXPECT_EQ(loaded.atlas_texture_.height_, 4u);
    EXPECT_EQ(loaded.atlas_texture_.pixels_, original.atlas_texture_.pixels_);
    ASSERT_EQ(loaded.glyphs_.size(), 2u);
    EXPECT_FLOAT_EQ(loaded.glyphs_.at('A').advance_, 0.6f);

    std::filesystem::remove_all(temp_dir);
}

TEST(TextLayoutTest, Layout2DAnd3DWithAlignmentAndNewlines) {
    const auto font = make_synthetic_font();

    const auto quads_2d = vulcal::scene::TextLayout::layout(font, "AA\nA", {
        .font_size_ = 20.0f,
        .h_align_   = vulcal::scene::TextHAlign::Center,
        .v_align_   = vulcal::scene::TextVAlign::Top,
        .y_up_      = false,
    });
    ASSERT_EQ(quads_2d.size(), 3u);
    // Line 1 ("AA") width = 1.2 * 20 = 24, centered -> starts at x = -12.
    EXPECT_NEAR(quads_2d[0].rect_.x, -12.0f + 0.05f * 20.0f, 1e-4f);
    // Second line should be below first line in Y-down space.
    EXPECT_GT(quads_2d[2].rect_.y, quads_2d[0].rect_.y);

    const auto quads_3d = vulcal::scene::TextLayout::layout(font, "A\nA", {
        .font_size_ = 1.0f,
        .h_align_   = vulcal::scene::TextHAlign::Left,
        .v_align_   = vulcal::scene::TextVAlign::Top,
        .y_up_      = true,
    });
    ASSERT_EQ(quads_3d.size(), 2u);
    // Second line should be lower (smaller Y) in Y-up space.
    EXPECT_LT(quads_3d[1].rect_.y, quads_3d[0].rect_.y);
}

TEST(UISceneSchemaTest, SerializeAndDeserializeUIComponents) {
    vulcal::scene::Scene scene;
    auto canvas = scene.create_entity("Canvas");
    scene.add_component<vulcal::scene::UICanvasComponent>(canvas).sorting_order_ = 3;

    auto label = scene.create_entity("Label");
    scene.set_parent(label, canvas, false);
    auto& rt = scene.add_component<vulcal::scene::RectTransformComponent>(label);
    rt.anchored_position_ = { 16.0f, 24.0f };
    auto& txt = scene.add_component<vulcal::scene::UITextComponent>(label);
    txt.text_      = "Hello UI";
    txt.font_size_ = 32.0f;

    auto billboard = scene.create_entity("Sign");
    auto& wt = scene.add_component<vulcal::scene::WorldTextComponent>(billboard);
    wt.text_      = "Shop";
    wt.billboard_ = vulcal::scene::BillboardMode::Cylindrical;

    const auto temp_dir = std::filesystem::current_path() / "_vulcal_ui_scene_test_tmp";
    std::filesystem::create_directories(temp_dir);
    const auto scene_path = temp_dir / "ui_test.vscene";

    vulcal::scene::SceneSerializer::serialize(scene, scene_path);
    const auto restored = vulcal::scene::SceneSerializer::deserialize(scene_path);
    ASSERT_NE(restored, nullptr);

    auto restored_label = restored->find_by_id(scene.get_component<vulcal::scene::IDComponent>(label).id_);
    ASSERT_TRUE(restored_label.valid());
    EXPECT_EQ(restored->get_component<vulcal::scene::UITextComponent>(restored_label).text_, "Hello UI");
    EXPECT_FLOAT_EQ(restored->get_component<vulcal::scene::RectTransformComponent>(restored_label).anchored_position_.x, 16.0f);

    auto restored_sign = restored->find_by_id(scene.get_component<vulcal::scene::IDComponent>(billboard).id_);
    ASSERT_TRUE(restored_sign.valid());
    EXPECT_EQ(restored->get_component<vulcal::scene::WorldTextComponent>(restored_sign).billboard_,
              vulcal::scene::BillboardMode::Cylindrical);

    std::filesystem::remove_all(temp_dir);
}
