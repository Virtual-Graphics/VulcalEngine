#pragma once

#include "base/window.h"
#include "rhi/device.h"
#include "rhi/rhi_init.h"

#include <memory>

namespace engine {

class GraphicsContext {
public:
    virtual ~GraphicsContext() = default;
    virtual vulchovy::rhi::Device& device() const = 0;
    virtual bool begin_frame(uint32_t width, uint32_t height) = 0;
    virtual void end_frame() = 0;
};

struct Graphics {
    // The context must be destroyed before its window.
    std::unique_ptr<base::Window> window;
    std::unique_ptr<GraphicsContext> context;
};

Graphics create_graphics(vulchovy::rhi::GraphicsAPI api, const base::WindowProps& props);

} // namespace engine
