#pragma once

#include "rhi/rhi_init.h"

#include <cstdint>
#include <imgui.h>
#include <memory>

namespace base {
class Window;
}

namespace vulchovy::rhi {
class Device;
class ImageView;
}

namespace apps {

// Owns the SDL3 platform backend and the graphics API renderer backend for one
// ImGui context. Implementations are selected by the active GraphicsAPI.
class ImGuiRenderer {
public:
    virtual ~ImGuiRenderer() = default;

    // Starts a new frame for the platform and renderer backends.
    virtual void new_frame() = 0;
    // Submits finalized UI draw data to the window backbuffer.
    virtual void render(ImDrawData* draw_data, std::uint32_t width, std::uint32_t height) = 0;
    // Borrows the backend texture identifier for the view. The view must be
    // retained while ImGui uses the reference.
    virtual ImTextureRef texture_ref(const vulchovy::rhi::ImageView& view) = 0;
    // True when the backend stores image origin at the bottom-left, so ImGui
    // image UVs must be flipped vertically (OpenGL).
    virtual bool texture_origin_bottom_left() const = 0;
};

std::unique_ptr<ImGuiRenderer> create_imgui_renderer(vulchovy::rhi::GraphicsAPI api, base::Window& window,
                                                     vulchovy::rhi::Device& device);

} // namespace apps
