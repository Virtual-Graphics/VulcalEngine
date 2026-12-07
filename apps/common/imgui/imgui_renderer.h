#pragma once

#include "render/frame_graph/frame_graph.h"
#include "rhi/rendering_info.h"
#include "rhi/rhi_init.h"

#include <glm/vec4.hpp>
#include <imgui.h>
#include <memory>
#include <span>

namespace base {
class Window;
}

namespace vulchovy::rhi {
class Device;
class ImageView;
} // namespace vulchovy::rhi

namespace apps {

// Owns the SDL3 platform backend and pure-RHI ImGui rendering resources for one ImGui context.
class ImGuiRenderer {
public:
    virtual ~ImGuiRenderer() = default;

    // Starts a new frame for the SDL3 platform backend.
    virtual void new_frame() = 0;

    // Registers an ImGui graphics pass into graph targeting target_color.
    virtual void add_to_graph(vulchovy::render::fg::FrameGraph& graph,
                              vulchovy::render::fg::ImageHandle target_color,
                              std::span<const vulchovy::render::fg::ImageHandle> sampled_inputs,
                              ImDrawData* draw_data,
                              vulchovy::rhi::LoadOp load_op = vulchovy::rhi::LoadOp::Clear,
                              const glm::vec4& clear_color = { 0.08f, 0.08f, 0.08f, 1.0f }) = 0;

    // Borrows the backend texture identifier for the view.
    virtual ImTextureRef texture_ref(const vulchovy::rhi::ImageView& view) = 0;

    // True when the backend stores image origin at the bottom-left, so ImGui image UVs must be flipped.
    virtual bool texture_origin_bottom_left() const = 0;
};

std::unique_ptr<ImGuiRenderer> create_imgui_renderer(vulchovy::rhi::GraphicsAPI api, base::Window& window,
                                                     vulchovy::rhi::Device& device);

} // namespace apps
