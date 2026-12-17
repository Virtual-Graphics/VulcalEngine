#pragma once

#include "render/render_data.h"
#include "scene/scene_debug_draw.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <glm/vec3.hpp>

namespace editor {

struct DebugPanelInput {
    float frame_time_seconds        = 0.0f;
    vulchovy::render::RenderStats render_stats{};
    std::uint32_t viewport_width    = 0;
    std::uint32_t viewport_height   = 0;
    std::size_t   entity_count      = 0;
    bool          playing           = false;
    bool          using_primary_cam = false;
    glm::vec3     camera_position{ 0.0f };
    float         max_anisotropy     = 1.0f;
    bool*         show_grid          = nullptr;
    bool*         show_debug_lines   = nullptr;
    vulcal::scene::SceneDebugDrawOptions* debug_draw_options = nullptr;
};

class DebugPanel {
public:
    void draw(bool& open, const DebugPanelInput& input);

private:
    static constexpr std::size_t kHistorySize = 120;
    std::array<float, kHistorySize> frame_times_ms_{};
    std::size_t history_offset_ = 0;
    std::size_t history_count_  = 0;
};

} // namespace editor
