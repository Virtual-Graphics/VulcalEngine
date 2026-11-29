#include "engine/sdl_gl_context.h"

#include "base/logger.h"
#include "base/profiler.h"
#include "rhi/opengl/device.h"

#include <SDL3/SDL.h>
#include <stdexcept>
#include <string>
#include <type_traits>

namespace engine {
namespace {

void forward_render_log(vulchovy::rhi::LogLevel level, std::string_view message) {
    using vulchovy::rhi::LogLevel;
    switch (level) {
        case LogLevel::Trace: base::log::trace("{}", message); break;
        case LogLevel::Debug: base::log::debug("{}", message); break;
        case LogLevel::Info: base::log::info("{}", message); break;
        case LogLevel::Warning: base::log::warn("{}", message); break;
        case LogLevel::Error: base::log::error("{}", message); break;
    }
}

} // namespace

void SdlGlContext::prepare_attributes() {
    if (!SDL_WasInit(SDL_INIT_VIDEO) && !SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        throw std::runtime_error(std::string("SDL video initialization failed: ") + SDL_GetError());
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 6);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
}

SdlGlContext::SdlGlContext(SDL_Window* window) : window_(window) {
    using Context = std::unique_ptr<std::remove_pointer_t<SDL_GLContext>, decltype(&SDL_GL_DestroyContext)>;
    Context context(SDL_GL_CreateContext(window), SDL_GL_DestroyContext);
    if (!context) throw std::runtime_error(std::string("SDL_GL_CreateContext failed: ") + SDL_GetError());
    if (!SDL_GL_MakeCurrent(window, context.get())) {
        throw std::runtime_error(std::string("SDL_GL_MakeCurrent failed: ") + SDL_GetError());
    }
    if (!SDL_GL_SetSwapInterval(0)) base::log::warn("Could not disable VSync: {}", SDL_GetError());

    device_ = vulchovy::rhi::opengl::create_device(
            [](const char* name) { return SDL_GL_GetProcAddress(name); }, { .log = forward_render_log });
    context_ = context.release();
}

SdlGlContext::~SdlGlContext() {
    device_.reset();
    SDL_GL_DestroyContext(static_cast<SDL_GLContext>(context_));
}

void SdlGlContext::swap_buffers() const {
    VULCAL_PROFILE_SCOPE_NAMED("Swap buffers");
    SDL_GL_SwapWindow(window_);
}

} // namespace engine
