#include "common/imgui/imgui_renderer_opengl.h"

#include "base/window.h"
#include "rhi/opengl/device.h"
#include "rhi/opengl/image_view.h"

#include <SDL3/SDL.h>
#include <backends/imgui_impl_opengl3.h>
#include <backends/imgui_impl_sdl3.h>
#include <stdexcept>

namespace apps {
namespace {

class OpenGLImGuiRenderer final : public ImGuiRenderer {
public:
    OpenGLImGuiRenderer(base::Window& window, vulchovy::rhi::gl::Device& device) : window_(window), device_(device) {
        const auto gl_context = SDL_GL_GetCurrentContext();
        if (gl_context == nullptr || SDL_GL_GetCurrentWindow() != window_.handle()) {
            throw std::logic_error("ImGuiRenderer requires the window's OpenGL context to be current");
        }

        if (!ImGui_ImplSDL3_InitForOpenGL(window_.handle(), gl_context)) {
            throw std::runtime_error("Failed to initialize ImGui's SDL3 backend");
        }
        sdl_initialized_ = true;

        try {
            if (!ImGui_ImplOpenGL3_Init("#version 460 core")) {
                throw std::runtime_error("Failed to initialize ImGui's OpenGL backend");
            }
            opengl_initialized_ = true;
        } catch (...) {
            ImGui_ImplSDL3_Shutdown();
            sdl_initialized_ = false;
            throw;
        }
    }

    ~OpenGLImGuiRenderer() override {
        if (opengl_initialized_) ImGui_ImplOpenGL3_Shutdown();
        if (sdl_initialized_) ImGui_ImplSDL3_Shutdown();
    }

    void new_frame() override {
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
    }

    void render(ImDrawData* draw_data, std::uint32_t width, std::uint32_t height) override {
        device_.bind_default_framebuffer(width, height);
        ImGui_ImplOpenGL3_RenderDrawData(draw_data);
        device_.invalidate_pipeline_state();
    }

    ImTextureRef texture_ref(const vulchovy::rhi::ImageView& view) override {
        const auto texture = vulchovy::rhi::gl::require_opengl_image_view(view).native_texture();
        return ImTextureRef{ static_cast<ImTextureID>(texture) };
    }

    bool texture_origin_bottom_left() const override { return true; }

private:
    base::Window& window_;
    vulchovy::rhi::gl::Device& device_;
    bool sdl_initialized_ = false;
    bool opengl_initialized_ = false;
};

} // namespace

std::unique_ptr<ImGuiRenderer> create_opengl_imgui_renderer(base::Window& window, vulchovy::rhi::Device& device) {
    return std::make_unique<OpenGLImGuiRenderer>(window,
        static_cast<vulchovy::rhi::gl::Device&>(device));
}

} // namespace apps
