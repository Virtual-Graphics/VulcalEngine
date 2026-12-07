#pragma once

#include "common/imgui/imgui_renderer.h"

#include <memory>

namespace base {
class Window;
}

namespace vulchovy::rhi {
class Device;
}

namespace apps {

std::unique_ptr<ImGuiRenderer> create_opengl_imgui_renderer(base::Window& window, vulchovy::rhi::Device& device);

} // namespace apps
