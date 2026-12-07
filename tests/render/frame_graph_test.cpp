#include "mock_rhi.h"

#include "render/frame_graph/frame_graph.h"

#include <gtest/gtest.h>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

namespace fg = vulchovy::render::fg;
using vulchovy::render::RenderContext;
using namespace vulchovy::rhi;
using namespace vulchovy::test;

class FrameGraphTest : public testing::Test {
protected:
    MockDevice        device_;
    fg::TransientPool pool_{ device_, /*unused_ttl_frames=*/2 };
    MockCommandBuffer cmd_;

    void run_graph(fg::FrameGraph& graph) {
        graph.compile();
        cmd_.reset_log();
        cmd_.begin();
        RenderContext ctx(device_, cmd_);
        graph.execute(ctx);
        cmd_.end();
    }
};

TEST_F(FrameGraphTest, LinearChainTopoSortAndExecutionOrder) {
    fg::FrameGraph graph(pool_);
    auto backbuffer = graph.import_backbuffer("Backbuffer", 1280, 720);

    std::vector<std::string> order;
    fg::ImageHandle tex_a{};
    fg::ImageHandle tex_b{};

    struct Empty {};
    graph.add_graphics_pass<Empty>("PassA",
        [&](fg::GraphicsBuilder& b, Empty&) {
            tex_a = b.create_image("TexA", { .format = ImageFormat::RGBA16Float, .extent = { 64, 64, 1 } });
            b.write_color(0, tex_a, { .load = LoadOp::Clear });
        },
        [&](const Empty&, const fg::Resources&, RenderContext&) { order.push_back("PassA"); });

    graph.add_graphics_pass<Empty>("PassB",
        [&](fg::GraphicsBuilder& b, Empty&) {
            b.read(tex_a, ResourceUsage::FragmentShaderRead);
            tex_b = b.create_image("TexB", { .format = ImageFormat::RGBA16Float, .extent = { 64, 64, 1 } });
            b.write_color(0, tex_b, { .load = LoadOp::Clear });
        },
        [&](const Empty&, const fg::Resources&, RenderContext&) { order.push_back("PassB"); });

    graph.add_graphics_pass<Empty>("PassC",
        [&](fg::GraphicsBuilder& b, Empty&) {
            b.read(tex_b, ResourceUsage::FragmentShaderRead);
            b.write_color(0, backbuffer.color, { .load = LoadOp::Clear });
        },
        [&](const Empty&, const fg::Resources&, RenderContext&) { order.push_back("PassC"); });

    run_graph(graph);

    EXPECT_EQ(graph.pass_count(), 3u);
    EXPECT_EQ(graph.live_pass_count(), 3u);
    EXPECT_EQ(order, (std::vector<std::string>{ "PassA", "PassB", "PassC" }));
}

TEST_F(FrameGraphTest, ConflictingSamePassSubresourceAccessThrows) {
    fg::FrameGraph graph(pool_);
    auto img = device_.create_image({ .format = ImageFormat::RGBA8UNorm, .extent = { 64, 64, 1 },
                                      .usage = ImageUsage::ColorAttachment | ImageUsage::Sampled });
    auto h = graph.import_image("RT", img, ResourceUsage::Undefined);

    struct Empty {};
    EXPECT_THROW(
        graph.add_graphics_pass<Empty>("SelfFeedbackPass",
            [&](fg::GraphicsBuilder& b, Empty&) {
                b.read(h, ResourceUsage::FragmentShaderRead);
                b.write_color(0, h, { .load = LoadOp::Clear });
            },
            [](const Empty&, const fg::Resources&, RenderContext&) {}),
        std::logic_error);
}

TEST_F(FrameGraphTest, DeadPassCullingSkipsUnconsumedShadowPassAndAllocations) {
    fg::FrameGraph graph(pool_);
    auto backbuffer = graph.import_backbuffer("Backbuffer", 800, 600);

    bool shadow_executed  = false;
    bool forward_executed = false;
    struct Empty {};

    graph.add_graphics_pass<Empty>("ShadowPass",
        [&](fg::GraphicsBuilder& b, Empty&) {
            auto sm = b.create_image("ShadowMap", { .format = ImageFormat::D32Float, .extent = { 1024, 1024, 1 } });
            b.write_depth(sm, { .load = LoadOp::Clear, .clear = 1.0f });
        },
        [&](const Empty&, const fg::Resources&, RenderContext&) { shadow_executed = true; });

    graph.add_graphics_pass<Empty>("ForwardPass",
        [&](fg::GraphicsBuilder& b, Empty&) {
            b.write_color(0, backbuffer.color, { .load = LoadOp::Clear });
            b.write_depth(backbuffer.depth, { .load = LoadOp::Clear, .clear = 1.0f });
        },
        [&](const Empty&, const fg::Resources&, RenderContext&) { forward_executed = true; });

    run_graph(graph);

    EXPECT_FALSE(graph.is_pass_live("ShadowPass"));
    EXPECT_TRUE(graph.is_pass_live("ForwardPass"));
    EXPECT_FALSE(shadow_executed);
    EXPECT_TRUE(forward_executed);
    EXPECT_EQ(device_.images_created, 0u);
}

TEST_F(FrameGraphTest, SideEffectPreventsCulling) {
    fg::FrameGraph graph(pool_);
    bool executed = false;
    struct Empty {};

    graph.add_pass<Empty>("DebugComputePass",
        [](fg::Builder& b, Empty&) { b.set_side_effect(true); },
        [&](const Empty&, const fg::Resources&, RenderContext&) { executed = true; });

    run_graph(graph);

    EXPECT_TRUE(graph.is_pass_live("DebugComputePass"));
    EXPECT_TRUE(executed);
}

TEST_F(FrameGraphTest, CSMParallelLayersAndCoalescedFullArrayBarrier) {
    fg::FrameGraph graph(pool_);
    auto backbuffer = graph.import_backbuffer("Backbuffer", 1280, 720);

    fg::ImageHandle csm{};
    int cascades_executed = 0;
    const ImageView* sampled_csm_view = nullptr;

    struct Empty {};
    for (std::uint32_t layer = 0; layer < 4; ++layer) {
        graph.add_graphics_pass<Empty>("Cascade" + std::to_string(layer),
            [&, layer](fg::GraphicsBuilder& b, Empty&) {
                if (layer == 0) {
                    csm = b.create_image("CSM", {
                        .format       = ImageFormat::D32Float,
                        .extent       = { 1024, 1024, 1 },
                        .mip_levels   = 1,
                        .array_layers = 4,
                    });
                }
                b.write_depth(csm, { .load = LoadOp::Clear, .clear = 1.0f }, fg::subresource_layer(layer));
            },
            [&](const Empty&, const fg::Resources&, RenderContext&) { ++cascades_executed; });
    }

    graph.add_graphics_pass<Empty>("ForwardPass",
        [&](fg::GraphicsBuilder& b, Empty&) {
            b.read(csm, ResourceUsage::FragmentShaderRead, fg::kAllSubresources);
            b.write_color(0, backbuffer.color, { .load = LoadOp::Clear });
        },
        [&](const Empty&, const fg::Resources& res, RenderContext&) {
            sampled_csm_view = &res.sampled_view(csm);
        });

    run_graph(graph);

    // All 4 cascades must stay live (no false culling of layers 0..2).
    EXPECT_EQ(cascades_executed, 4);
    EXPECT_EQ(graph.live_pass_count(), 5u);
    ASSERT_NE(sampled_csm_view, nullptr);
    EXPECT_EQ(sampled_csm_view->desc().type, ImageViewType::D2Array);
    EXPECT_EQ(sampled_csm_view->desc().aspect, ImageAspect::Depth);
    EXPECT_EQ(sampled_csm_view->desc().range.array_layer_count, 4u);

    // Find the barrier right before ForwardPass: all 4 layers must be coalesced into 1 ImageBarrier!
    const RecordedBarrier* forward_barrier = nullptr;
    for (std::size_t i = 0; i + 1 < cmd_.commands.size(); ++i) {
        if (auto* begin = std::get_if<RecordedBeginRendering>(&cmd_.commands[i + 1]);
            begin && begin->info.debug_name == "ForwardPass") {
            forward_barrier = std::get_if<RecordedBarrier>(&cmd_.commands[i]);
        }
    }
    ASSERT_NE(forward_barrier, nullptr);
    ASSERT_EQ(forward_barrier->images.size(), 1u);
    const auto& b = forward_barrier->images[0];
    EXPECT_EQ(b.before, ResourceUsage::DepthStencilWrite);
    EXPECT_EQ(b.after, ResourceUsage::FragmentShaderRead);
    EXPECT_FALSE(b.discard);
    EXPECT_EQ(b.range.base_array_layer, 0u);
    EXPECT_EQ(b.range.array_layer_count, 4u);
}

TEST_F(FrameGraphTest, BloomSameImageMipChainComputesMipExtentsWithoutCycle) {
    fg::FrameGraph graph(pool_);
    auto backbuffer = graph.import_backbuffer("Backbuffer", 64, 64);

    fg::ImageHandle bloom{};
    struct Empty {};

    graph.add_graphics_pass<Empty>("Mip0Write",
        [&](fg::GraphicsBuilder& b, Empty&) {
            bloom = b.create_image("BloomChain", {
                .format     = ImageFormat::RGBA16Float,
                .extent     = { 64, 64, 1 },
                .mip_levels = 4,
            });
            b.write_color(0, bloom, { .load = LoadOp::Clear }, fg::subresource_mip(0));
        },
        [](const Empty&, const fg::Resources&, RenderContext&) {});

    for (std::uint32_t mip = 1; mip < 4; ++mip) {
        graph.add_graphics_pass<Empty>("DownsampleMip" + std::to_string(mip),
            [&, mip](fg::GraphicsBuilder& b, Empty&) {
                b.read(bloom, ResourceUsage::FragmentShaderRead, fg::subresource_mip(mip - 1));
                b.write_color(0, bloom, { .load = LoadOp::DontCare }, fg::subresource_mip(mip));
            },
            [](const Empty&, const fg::Resources&, RenderContext&) {});
    }

    graph.add_graphics_pass<Empty>("Composite",
        [&](fg::GraphicsBuilder& b, Empty&) {
            b.read(bloom, ResourceUsage::FragmentShaderRead, fg::subresource_mip(3));
            b.write_color(0, backbuffer.color, { .load = LoadOp::Clear });
        },
        [](const Empty&, const fg::Resources&, RenderContext&) {});

    run_graph(graph);

    EXPECT_EQ(graph.live_pass_count(), 5u);

    std::vector<std::pair<std::uint32_t, std::uint32_t>> mip_extents;
    for (const auto& rec : cmd_.commands) {
        if (const auto* begin = std::get_if<RecordedBeginRendering>(&rec)) {
            if (begin->info.debug_name.starts_with("Mip0") || begin->info.debug_name.starts_with("Downsample")) {
                mip_extents.emplace_back(begin->info.width, begin->info.height);
            }
        }
    }
    EXPECT_EQ(mip_extents, (std::vector<std::pair<std::uint32_t, std::uint32_t>>{
                               { 64, 64 }, { 32, 32 }, { 16, 16 }, { 8, 8 } }));
}

TEST_F(FrameGraphTest, DepthReadOnlyAndSampledInSamePassMergesCompatibly) {
    fg::FrameGraph graph(pool_);
    auto backbuffer = graph.import_backbuffer("Backbuffer", 256, 256);
    fg::ImageHandle depth{};
    const ImageView* sampled_depth = nullptr;

    struct Empty {};
    graph.add_graphics_pass<Empty>("GBuffer",
        [&](fg::GraphicsBuilder& b, Empty&) {
            depth = b.create_image("SceneDepth", {
                .format = ImageFormat::D24UNormS8UInt,
                .extent = { 256, 256, 1 },
            });
            b.write_depth(depth, { .load = LoadOp::Clear, .clear = 1.0f });
        },
        [](const Empty&, const fg::Resources&, RenderContext&) {});

    graph.add_graphics_pass<Empty>("LightingAndDecals",
        [&](fg::GraphicsBuilder& b, Empty&) {
            // Same pass both uses depth as read-only depth attachment AND samples it in fragment shader!
            auto color = b.create_image("HDR", { .format = ImageFormat::RGBA16Float, .extent = { 256, 256, 1 } });
            b.write_color(0, color, { .load = LoadOp::Clear });
            b.read_depth(depth);
            b.read(depth, ResourceUsage::FragmentShaderRead);
            b.set_side_effect(true);
        },
        [&](const Empty&, const fg::Resources& res, RenderContext&) {
            sampled_depth = &res.sampled_view(depth);
        });

    (void)backbuffer;
    run_graph(graph);

    ASSERT_NE(sampled_depth, nullptr);
    // D24S8 sampled view must pick ImageAspect::Depth (not DepthStencil)!
    EXPECT_EQ(sampled_depth->desc().aspect, ImageAspect::Depth);

    // Barrier before LightingAndDecals must transition depth to DepthStencilReadOnlyAndFragmentRead.
    bool found_merged_barrier = false;
    for (const auto& rec : cmd_.commands) {
        if (const auto* bar = std::get_if<RecordedBarrier>(&rec)) {
            for (const auto& ib : bar->images) {
                if (ib.before == ResourceUsage::DepthStencilWrite &&
                    ib.after == ResourceUsage::DepthStencilReadOnlyAndFragmentRead) {
                    found_merged_barrier = true;
                }
            }
        }
    }
    EXPECT_TRUE(found_merged_barrier);
}

TEST_F(FrameGraphTest, TransientIntraFrameAliasingReusesPhysicalImageWithDiscardBarrier) {
    fg::FrameGraph graph(pool_);
    auto backbuffer = graph.import_backbuffer("Backbuffer", 128, 128);

    fg::ImageHandle rt_a{};
    fg::ImageHandle rt_mid{};
    fg::ImageHandle rt_b{};
    const Image* phys_a = nullptr;
    const Image* phys_b = nullptr;

    struct Empty {};
    // Pass 0 writes rt_a
    graph.add_graphics_pass<Empty>("Pass0",
        [&](fg::GraphicsBuilder& b, Empty&) {
            rt_a = b.create_image("RT_A", { .format = ImageFormat::RGBA16Float, .extent = { 128, 128, 1 } });
            b.write_color(0, rt_a, { .load = LoadOp::Clear });
        },
        [&](const Empty&, const fg::Resources& res, RenderContext&) { phys_a = &res.image(rt_a); });

    // Pass 1 reads rt_a (lifetime of rt_a ends here!) and writes rt_mid (different format so no conflict)
    graph.add_graphics_pass<Empty>("Pass1",
        [&](fg::GraphicsBuilder& b, Empty&) {
            b.read(rt_a, ResourceUsage::FragmentShaderRead);
            rt_mid = b.create_image("RT_Mid", { .format = ImageFormat::RGBA8UNorm, .extent = { 128, 128, 1 } });
            b.write_color(0, rt_mid, { .load = LoadOp::Clear });
        },
        [](const Empty&, const fg::Resources&, RenderContext&) {});

    // Pass 2 reads rt_mid and writes rt_b (same desc as rt_a -> MUST alias rt_a's physical MockImage!)
    graph.add_graphics_pass<Empty>("Pass2",
        [&](fg::GraphicsBuilder& b, Empty&) {
            b.read(rt_mid, ResourceUsage::FragmentShaderRead);
            rt_b = b.create_image("RT_B", { .format = ImageFormat::RGBA16Float, .extent = { 128, 128, 1 } });
            b.write_color(0, rt_b, { .load = LoadOp::Clear });
        },
        [&](const Empty&, const fg::Resources& res, RenderContext&) { phys_b = &res.image(rt_b); });

    // Pass 3 reads rt_b and writes backbuffer
    graph.add_graphics_pass<Empty>("Pass3",
        [&](fg::GraphicsBuilder& b, Empty&) {
            b.read(rt_b, ResourceUsage::FragmentShaderRead);
            b.write_color(0, backbuffer.color, { .load = LoadOp::Clear });
        },
        [](const Empty&, const fg::Resources&, RenderContext&) {});

    run_graph(graph);

    ASSERT_NE(phys_a, nullptr);
    EXPECT_EQ(phys_a, phys_b); // Exact physical object reused intra-frame!
    EXPECT_EQ(device_.images_created, 2u); // Only 1 RGBA16F + 1 RGBA8

    // Check Pass2's pre-barrier for phys_b: before = FragmentShaderRead (WAR protection), discard = true!
    bool found_alias_barrier = false;
    for (std::size_t i = 0; i + 1 < cmd_.commands.size(); ++i) {
        if (const auto* begin = std::get_if<RecordedBeginRendering>(&cmd_.commands[i + 1]);
            begin && begin->info.debug_name == "Pass2") {
            if (const auto* bar = std::get_if<RecordedBarrier>(&cmd_.commands[i])) {
                for (const auto& ib : bar->images) {
                    if (ib.image == phys_b && ib.before == ResourceUsage::FragmentShaderRead &&
                        ib.after == ResourceUsage::ColorAttachmentWrite && ib.discard) {
                        found_alias_barrier = true;
                    }
                }
            }
        }
    }
    EXPECT_TRUE(found_alias_barrier);
}

TEST_F(FrameGraphTest, TransientCrossFramePoolAndTTLEviction) {
    std::vector<std::shared_ptr<const void>> deferred;
    auto defer_fn = [&](std::shared_ptr<const void> obj) { deferred.push_back(std::move(obj)); };

    auto run_single_frame = [&](std::uint64_t frame_idx, bool allocate_shadow) {
        pool_.begin_frame(frame_idx, defer_fn);
        fg::FrameGraph graph(pool_);
        auto bb = graph.import_backbuffer("BB", 128, 128);
        fg::ImageHandle sm{};
        struct Empty {};
        if (allocate_shadow) {
            graph.add_graphics_pass<Empty>("Shadow",
                [&](fg::GraphicsBuilder& b, Empty&) {
                    sm = b.create_image("SM", { .format = ImageFormat::D32Float, .extent = { 512, 512, 1 } });
                    b.write_depth(sm, { .load = LoadOp::Clear, .clear = 1.0f });
                },
                [](const Empty&, const fg::Resources&, RenderContext&) {});
        }
        graph.add_graphics_pass<Empty>("Main",
            [&](fg::GraphicsBuilder& b, Empty&) {
                if (sm) b.read(sm, ResourceUsage::FragmentShaderRead);
                b.write_color(0, bb.color, { .load = LoadOp::Clear });
            },
            [](const Empty&, const fg::Resources&, RenderContext&) {});
        run_graph(graph);
    };

    // Frames 1..3: steady-state pool reuse -> only 1 image created total.
    run_single_frame(1, true);
    run_single_frame(2, true);
    run_single_frame(3, true);
    EXPECT_EQ(device_.images_created, 1u);
    EXPECT_EQ(pool_.cached_image_count(), 1u);
    EXPECT_TRUE(deferred.empty());

    // Frames 4..6: stop using shadow map; TTL = 2 -> evicted on frame 6 (6 - 3 > 2).
    run_single_frame(4, false);
    run_single_frame(5, false);
    EXPECT_EQ(pool_.cached_image_count(), 1u);
    run_single_frame(6, false);
    EXPECT_EQ(pool_.cached_image_count(), 0u);
    EXPECT_FALSE(deferred.empty());
}

TEST_F(FrameGraphTest, StoreOpOptimizedToDontCareWhenTransientLifetimeEnds) {
    fg::FrameGraph graph(pool_);
    auto external_img = device_.create_image({ .format = ImageFormat::RGBA8UNorm, .extent = { 64, 64, 1 },
                                               .usage = ImageUsage::ColorAttachment });
    auto ext_handle = graph.import_image("ExternalColor", external_img, ResourceUsage::Undefined);

    struct Empty {};
    graph.add_graphics_pass<Empty>("Pass",
        [&](fg::GraphicsBuilder& b, Empty&) {
            auto transient_depth = b.create_image("TempDepth", { .format = ImageFormat::D32Float, .extent = { 64, 64, 1 } });
            b.write_color(0, ext_handle, { .load = LoadOp::Clear });
            b.write_depth(transient_depth, { .load = LoadOp::Clear, .clear = 1.0f });
        },
        [](const Empty&, const fg::Resources&, RenderContext&) {});

    run_graph(graph);

    const RecordedBeginRendering* begin = nullptr;
    for (const auto& rec : cmd_.commands) {
        if (const auto* b = std::get_if<RecordedBeginRendering>(&rec)) begin = b;
    }
    ASSERT_NE(begin, nullptr);
    ASSERT_EQ(begin->info.colors.size(), 1u);
    EXPECT_EQ(begin->info.colors[0].ops.store, StoreOp::Store); // Imported -> Store
    ASSERT_TRUE(begin->info.depth.has_value());
    EXPECT_EQ(begin->info.depth->ops.store, StoreOp::DontCare); // Dead transient -> DontCare!
}

TEST_F(FrameGraphTest, ExecuteThrowsOnUndeclaredResourceAccess) {
    fg::FrameGraph graph(pool_);
    auto bb = graph.import_backbuffer("BB", 64, 64);
    auto extra = device_.create_image({ .format = ImageFormat::RGBA8UNorm, .extent = { 64, 64, 1 },
                                        .usage = ImageUsage::Sampled });
    auto extra_h = graph.import_image("UndeclaredTex", extra, ResourceUsage::FragmentShaderRead);

    struct Empty {};
    graph.add_graphics_pass<Empty>("BadPass",
        [&](fg::GraphicsBuilder& b, Empty&) {
            b.write_color(0, bb.color, { .load = LoadOp::Clear });
        },
        [&](const Empty&, const fg::Resources& res, RenderContext&) {
            (void)res.image(extra_h);
        });

    graph.compile();
    cmd_.begin();
    RenderContext ctx(device_, cmd_);
    EXPECT_THROW(graph.execute(ctx), std::logic_error);
}

TEST_F(FrameGraphTest, MRTAndAttachmentFormatsPopulatedAccurately) {
    fg::FrameGraph graph(pool_);
    AttachmentFormats observed{};
    struct Empty {};

    graph.add_graphics_pass<Empty>("GBufferPass",
        [&](fg::GraphicsBuilder& b, Empty&) {
            auto albedo = b.create_image("Albedo", { .format = ImageFormat::RGBA8UNorm,  .extent = { 256, 128, 1 } });
            auto normal = b.create_image("Normal", { .format = ImageFormat::RGBA16Float, .extent = { 256, 128, 1 } });
            auto orm    = b.create_image("ORM",    { .format = ImageFormat::RGBA8UNorm,  .extent = { 256, 128, 1 } });
            auto depth  = b.create_image("Depth",  { .format = ImageFormat::D32Float,    .extent = { 256, 128, 1 } });
            b.write_color(2, orm,    { .load = LoadOp::Clear }); // Intentionally out-of-order slot registration
            b.write_color(0, albedo, { .load = LoadOp::Clear });
            b.write_color(1, normal, { .load = LoadOp::Clear });
            b.write_depth(depth,     { .load = LoadOp::Clear, .clear = 1.0f });
            b.set_side_effect(true);
        },
        [&](const Empty&, const fg::Resources& res, RenderContext&) {
            observed = res.attachment_formats();
        });

    run_graph(graph);

    EXPECT_EQ(observed.color_count, 3u);
    EXPECT_EQ(observed.color_formats[0], ImageFormat::RGBA8UNorm);
    EXPECT_EQ(observed.color_formats[1], ImageFormat::RGBA16Float);
    EXPECT_EQ(observed.color_formats[2], ImageFormat::RGBA8UNorm);
    ASSERT_TRUE(observed.depth_format.has_value());
    EXPECT_EQ(*observed.depth_format, ImageFormat::D32Float);
    EXPECT_EQ(observed.samples, 1u);
}

TEST_F(FrameGraphTest, BlackboardAndLinearArenaLifecycle) {
    int destructed = 0;
    struct Tracked {
        int* counter;
        int  value;
        ~Tracked() { ++(*counter); }
    };

    fg::Blackboard bb;
    EXPECT_FALSE(bb.has<Tracked>());
    EXPECT_EQ(bb.try_get<Tracked>(), nullptr);
    EXPECT_THROW((void)bb.get<Tracked>(), std::out_of_range);

    auto& entry = bb.add<Tracked>(&destructed, 42);
    EXPECT_EQ(entry.value, 42);
    EXPECT_TRUE(bb.has<Tracked>());
    EXPECT_EQ(bb.get<Tracked>().value, 42);
    EXPECT_THROW((void)bb.add<Tracked>(&destructed, 99), std::logic_error);

    bb.clear();
    EXPECT_EQ(destructed, 1);
    EXPECT_FALSE(bb.has<Tracked>());
}

TEST_F(FrameGraphTest, GraphVizExportIncludesLiveAndCulledPasses) {
    fg::FrameGraph graph(pool_);
    auto bb = graph.import_backbuffer("Backbuffer", 640, 480);
    struct Empty {};

    graph.add_graphics_pass<Empty>("DeadPass",
        [](fg::GraphicsBuilder& b, Empty&) {
            auto t = b.create_image("Unused", { .format = ImageFormat::RGBA8UNorm, .extent = { 32, 32, 1 } });
            b.write_color(0, t, { .load = LoadOp::Clear });
        },
        [](const Empty&, const fg::Resources&, RenderContext&) {});

    graph.add_graphics_pass<Empty>("MainPass",
        [&](fg::GraphicsBuilder& b, Empty&) {
            b.write_color(0, bb.color, { .load = LoadOp::Clear });
        },
        [](const Empty&, const fg::Resources&, RenderContext&) {});

    graph.compile();
    const std::string dot = graph.dump_graphviz();

    EXPECT_NE(dot.find("digraph FrameGraph"), std::string::npos);
    EXPECT_NE(dot.find("DeadPass"), std::string::npos);
    EXPECT_NE(dot.find("CULLED"), std::string::npos);
    EXPECT_NE(dot.find("MainPass"), std::string::npos);
}

} // namespace
