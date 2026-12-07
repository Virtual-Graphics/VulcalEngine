#include "engine/application.h"

#include "base/profiler.h"

#include <chrono>

#include "base/logger.h"
#include "engine/layer.h"
#include "engine/vulchovy_log.h"

namespace engine {

Application::Application(const ApplicationCreateInfo& info) : info_(info) {
    base::initLogger();
    base::log::info("[core] Starting application '{}' ({}x{})", info_.title, info_.width, info_.height);

    vulchovy::rhi::set_logger(make_vulchovy_logger());
    graphics_ = create_graphics(info.graphics_api, { .title = info.title, .width = info.width, .height = info.height });
}

Application::~Application() {
    base::log::info("[core] Shutting down application '{}'", info_.title);
    layer_stack_.detach_all();
    graphics_.context.reset();
    graphics_.window.reset();
    spdlog::default_logger()->flush();
}

void Application::push_layer(std::unique_ptr<Layer> layer) {
    base::log::debug("[core] Pushing layer '{}'", layer->get_name());
    layer->application_ = this;
    layer_stack_.push_layer(std::move(layer));
}

void Application::push_overlay(std::unique_ptr<Layer> overlay) {
    base::log::debug("[core] Pushing overlay '{}'", overlay->get_name());
    overlay->application_ = this;
    layer_stack_.push_overlay(std::move(overlay));
}

void Application::run() {
    VULCAL_PROFILE_SCOPE();
    base::log::info("[core] Entering main loop");
    VULCAL_PROFILE_THREAD("Main");
    running_ = true;
    auto last = std::chrono::high_resolution_clock::now();

    auto& window = get_window();
    auto& context = *graphics_.context;
    while (running_ && !window.should_close()) {
        VULCAL_PROFILE_FRAME();
        VULCAL_PROFILE_SCOPE_NAMED("Frame");
        window.poll_events();

        const auto now = std::chrono::high_resolution_clock::now();
        const base::Timestep dt(std::chrono::duration<float>(now - last).count());
        last = now;
        VULCAL_PROFILE_PLOT("Frame/Delta (ms)", dt.get_milliseconds());

        if (!context.begin_frame(window.width(), window.height())) {
            continue;
        }

        {
            VULCAL_PROFILE_SCOPE_NAMED("Layer update");
            for (auto& layer : layer_stack_) {
                VULCAL_PROFILE_SCOPE_DYNAMIC(layer->get_name().c_str());
                layer->on_update(dt);
            }
        }

        {
            VULCAL_PROFILE_SCOPE_NAMED("Layer render");
            for (auto& layer : layer_stack_) {
                VULCAL_PROFILE_SCOPE_DYNAMIC(layer->get_name().c_str());
                layer->on_render();
            }
        }

        context.end_frame();
    }

    running_ = false;
    base::log::info("[core] Main loop exited");
}

} // namespace engine
