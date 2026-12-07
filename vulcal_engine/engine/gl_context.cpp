#include "engine/gl_context.h"

#include "base/logger.h"
#include "base/profiler.h"
#include "rhi/opengl/device.h"

#include <SDL3/SDL.h>
#include <stdexcept>
#include <string>
#include <type_traits>

namespace engine {

void GLContext::prepare_attributes() {
    if (!SDL_WasInit(SDL_INIT_VIDEO) && !SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        throw std::runtime_error(std::string("SDL video initialization failed: ") + SDL_GetError());
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 6);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
}

GLContext::GLContext(SDL_Window* window) : window_(window) {
    using Context = std::unique_ptr<std::remove_pointer_t<SDL_GLContext>, decltype(&SDL_GL_DestroyContext)>;
    
    Context context(SDL_GL_CreateContext(window), SDL_GL_DestroyContext);

    if (!context) { 
        throw std::runtime_error(std::string("SDL_GL_CreateContext failed: ") + SDL_GetError());
    }
    if (!SDL_GL_MakeCurrent(window, context.get())) {
        throw std::runtime_error(std::string("SDL_GL_MakeCurrent failed: ") + SDL_GetError());
    }
    if (!SDL_GL_SetSwapInterval(0)) { 
        base::log::warn("[render] Could not disable VSync: {}", SDL_GetError());
    }

    device_ = vulchovy::rhi::gl::create_device([](const char* name) { return SDL_GL_GetProcAddress(name); });    context_ = context.release();
}

GLContext::~GLContext() {
    device_.reset();
    SDL_GL_DestroyContext(static_cast<SDL_GLContext>(context_));
}

vulchovy::rhi::Device& GLContext::device() const { return *device_; }

bool GLContext::begin_frame(uint32_t width, uint32_t height) {
    if (width == 0 || height == 0) return false;
    device_->bind_default_framebuffer(width, height);
    return true;
}

void GLContext::end_frame() { 
    swap_buffers(); 
}

void GLContext::swap_buffers() const {
    VULCAL_PROFILE_SCOPE_NAMED("Swap buffers");
    SDL_GL_SwapWindow(window_);
}

} // namespace engine
