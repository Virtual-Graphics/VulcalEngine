#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "base/timestep.h"
#include "base/window.h"
#include "engine/layer_stack.h"
#include "engine/graphics.h"

namespace engine {

struct ApplicationCreateInfo {
    uint32_t width = 1280;
    uint32_t height = 720;
    std::string title = "VulcalEngine";
    vulchovy::rhi::GraphicsAPI graphics_api = vulchovy::rhi::GraphicsAPI::OpenGL;
};

class Application {
public:
    explicit Application(const ApplicationCreateInfo& info);
    ~Application();

    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;

    void run();

    base::Window& get_window() { return *graphics_.window; }
    vulchovy::rhi::Device& get_graphics_device() { return graphics_.context->device(); }
    vulchovy::rhi::GraphicsAPI get_graphics_api() const { return info_.graphics_api; }
    LayerStack& get_layer_stack() { return layer_stack_; }

    void push_layer(std::unique_ptr<Layer> layer);
    void push_overlay(std::unique_ptr<Layer> overlay);

private:
    ApplicationCreateInfo info_;
    Graphics graphics_;
    LayerStack layer_stack_;
    bool running_ = false;
};

} // namespace engine
