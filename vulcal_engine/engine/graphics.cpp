#include "engine/graphics.h"

#include "engine/gl_context.h"

#include <SDL3/SDL.h>

#include <stdexcept>
#include <utility>

namespace engine {

Graphics create_graphics(vulchovy::rhi::GraphicsAPI api, const base::WindowProps& props) {
    using vulchovy::rhi::GraphicsAPI;
    switch (api) {
        case GraphicsAPI::OpenGL: {
            // Hold a video reference while configuring GL, until Window owns its own.
            if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
                throw std::runtime_error(std::string("SDL video initialization failed: ") + SDL_GetError());
            }
            struct VideoReference {
                ~VideoReference() { SDL_QuitSubSystem(SDL_INIT_VIDEO); }
            } video;

            GLContext::prepare_attributes();
            auto window = std::make_unique<base::Window>(props, SDL_WINDOW_OPENGL);
            auto context = std::make_unique<GLContext>(window->handle());
            return { std::move(window), std::move(context) };
        }
        case GraphicsAPI::Vulkan:
            throw std::invalid_argument("The SDL Vulkan backend is not implemented");
    }
    throw std::invalid_argument("Unknown graphics API");
}

} // namespace engine
