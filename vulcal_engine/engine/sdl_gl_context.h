#pragma once

#include "rhi/device.h"

#include <memory>

struct SDL_Window;

namespace engine {

class SdlGlContext {
public:
    static void prepare_attributes();

    explicit SdlGlContext(SDL_Window* window);
    ~SdlGlContext();
    SdlGlContext(const SdlGlContext&) = delete;
    SdlGlContext& operator=(const SdlGlContext&) = delete;

    vulchovy::rhi::Device& device() const { return *device_; }
    void swap_buffers() const;

private:
    SDL_Window* window_;
    void* context_ = nullptr;
    std::unique_ptr<vulchovy::rhi::Device> device_;
};

} // namespace engine
