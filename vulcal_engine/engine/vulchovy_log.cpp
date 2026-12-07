#include "engine/vulchovy_log.h"

#include "base/logger.h"

namespace engine {
namespace {

void forward_vulchovy_log(vulchovy::rhi::LogLevel level, std::string_view message) {
    using vulchovy::rhi::LogLevel;
    switch (level) {
        case LogLevel::Trace: base::log::trace("[render] {}", message); break;
        case LogLevel::Debug: base::log::debug("[render] {}", message); break;
        case LogLevel::Info: base::log::info("[render] {}", message); break;
        case LogLevel::Warning: base::log::warn("[render] {}", message); break;
        case LogLevel::Error: base::log::error("[render] {}", message); break;
    }
}

} // namespace

vulchovy::rhi::Logger make_vulchovy_logger() {
    return vulchovy::rhi::Logger{ forward_vulchovy_log };
}

} // namespace engine
