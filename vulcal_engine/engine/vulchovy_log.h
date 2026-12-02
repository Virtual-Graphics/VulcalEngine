#pragma once

#include "rhi/log.h"

namespace engine {

// Builds a logger that forwards Vulchovy messages into the engine's spdlog logger.
vulchovy::rhi::Logger make_vulchovy_logger();

} // namespace engine
