#pragma once

#include "engine/graphics.h"

#include <memory>

struct SDL_Window;

namespace vulchovy::rhi::gl { class Device; }

namespace engine {

class GLContext final : public GraphicsContext {
public:
    static void prepare_attributes();

    explicit GLContext(SDL_Window* window);
    ~GLContext() override;
    GLContext(const GLContext&) = delete;
    GLContext& operator=(const GLContext&) = delete;

    vulchovy::rhi::Device& device() const override;
    bool begin_frame(uint32_t width, uint32_t height) override;
    void end_frame() override;
    void swap_buffers() const;

private:
    SDL_Window* window_;
    void* context_ = nullptr;
    std::unique_ptr<vulchovy::rhi::gl::Device> device_;
};

} // namespace engine
