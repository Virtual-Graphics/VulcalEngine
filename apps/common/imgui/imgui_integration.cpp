#include "common/imgui/imgui_integration.h"

#include "base/profiler.h"

#include "base/logger.h"
#include "base/window.h"
#include "common/imgui/imgui_renderer.h"

#include <SDL3/SDL.h>
#include <backends/imgui_impl_sdl3.h>
#include <imgui.h>
#include <stdexcept>

namespace apps {

ImGuiIntegration::ImGuiIntegration(base::Window& window, vulchovy::rhi::Device& device,
                                   vulchovy::rhi::GraphicsAPI api,
                                   std::function<void()> configure_fonts)
        : window_(window) {
    if (ImGui::GetCurrentContext() != nullptr) {
        throw std::logic_error("ImGuiIntegration requires a single ImGui context");
    }

    IMGUI_CHECKVERSION();
    context_ = ImGui::CreateContext();

    try {
        // Docking is available in the dependency; each application opts in.
        ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        ImGui::StyleColorsDark();
        if (configure_fonts) {
            configure_fonts();
        }

        // The renderer owns the SDL3 and graphics API backend pair.
        renderer_ = create_imgui_renderer(api, window_, device);

        window_.set_event_callback([this](const SDL_Event& event) {
            ImGui::SetCurrentContext(context_);
            ImGui_ImplSDL3_ProcessEvent(&event);
        });
        base::log::debug("[imgui] initialized ImGui backends");
    } catch (...) {
        shutdown();
        throw;
    }
}

ImGuiIntegration::~ImGuiIntegration() {
    window_.set_event_callback({});
    shutdown();
}

void ImGuiIntegration::begin_frame() {
    VULCAL_PROFILE_SCOPE();
    ImGui::SetCurrentContext(context_);
    renderer_->new_frame();
    ImGui::NewFrame();
}

void ImGuiIntegration::end_frame() {
    VULCAL_PROFILE_SCOPE();
    ImGui::SetCurrentContext(context_);
    ImGui::Render();
}

void ImGuiIntegration::add_to_graph(vulchovy::render::fg::FrameGraph& graph,
                                    vulchovy::render::fg::ImageHandle target_color,
                                    std::span<const vulchovy::render::fg::ImageHandle> sampled_inputs,
                                    vulchovy::rhi::LoadOp load_op,
                                    const glm::vec4& clear_color) {
    VULCAL_PROFILE_SCOPE();
    ImGui::SetCurrentContext(context_);
    renderer_->add_to_graph(graph, target_color, sampled_inputs, ImGui::GetDrawData(), load_op, clear_color);
}

bool ImGuiIntegration::wants_mouse() const {
    ImGui::SetCurrentContext(context_);
    return ImGui::GetIO().WantCaptureMouse;
}

bool ImGuiIntegration::wants_keyboard() const {
    ImGui::SetCurrentContext(context_);
    return ImGui::GetIO().WantCaptureKeyboard;
}

void ImGuiIntegration::shutdown() {
    base::log::debug("[imgui] shutting down");
    ImGui::SetCurrentContext(context_);
    renderer_.reset();
    if (context_ != nullptr) {
        ImGui::DestroyContext(context_);
        context_ = nullptr;
    }
}

} // namespace apps
