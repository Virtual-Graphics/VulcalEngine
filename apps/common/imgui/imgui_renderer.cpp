#include "common/imgui/imgui_renderer.h"

#include "common/imgui/imgui_renderer_opengl.h"

#include <stdexcept>

namespace apps {

std::unique_ptr<ImGuiRenderer> create_imgui_renderer(vulchovy::rhi::GraphicsAPI api, base::Window& window,
                                                     vulchovy::rhi::Device& device) {
    switch (api) {
        case vulchovy::rhi::GraphicsAPI::OpenGL:
            return create_opengl_imgui_renderer(window, device);
        case vulchovy::rhi::GraphicsAPI::Vulkan:
            throw std::invalid_argument("The ImGui Vulkan backend is not implemented");
    }
    throw std::invalid_argument("Unknown graphics API");
}

} // namespace apps
