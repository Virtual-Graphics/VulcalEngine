#include "vulcal_editor/panels/debug_panel.h"

#include <algorithm>
#include <imgui.h>

namespace editor {
namespace {

void draw_pass_stat_row(const char* label, std::uint32_t drawn, std::uint32_t culled) {
    const std::uint32_t total = drawn + culled;
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::TextUnformatted(label);
    ImGui::TableSetColumnIndex(1);
    ImGui::Text("%u", drawn);
    ImGui::TableSetColumnIndex(2);
    if (total > 0) {
        const float pct = 100.0f * static_cast<float>(culled) / static_cast<float>(total);
        ImGui::Text("%u (%.0f%%)", culled, pct);
    } else {
        ImGui::TextUnformatted("0");
    }
}

} // namespace

void DebugPanel::draw(bool& open, const DebugPanelInput& input) {
    const float frame_ms = input.frame_time_seconds * 1000.0f;
    frame_times_ms_[history_offset_] = frame_ms;
    history_offset_                  = (history_offset_ + 1) % kHistorySize;
    if (history_count_ < kHistorySize) {
        ++history_count_;
    }

    if (!open) return;

    if (!ImGui::Begin("Debug", &open)) {
        ImGui::End();
        return;
    }

    const ImGuiTreeNodeFlags section_flags = ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_Framed;

    if (ImGui::CollapsingHeader("Performance", section_flags)) {
        const float fps = ImGui::GetIO().Framerate;
        ImGui::Text("FPS: %.1f (%.2f ms)", fps, frame_ms);

        float max_ms = 16.7f;
        for (std::size_t i = 0; i < history_count_; ++i) {
            max_ms = std::max(max_ms, frame_times_ms_[i]);
        }
        ImGui::PlotLines(
            "##FrameTime",
            frame_times_ms_.data(),
            static_cast<int>(kHistorySize),
            static_cast<int>(history_offset_),
            nullptr,
            0.0f,
            max_ms * 1.15f,
            ImVec2(-1.0f, 44.0f));
    }

    if (ImGui::CollapsingHeader("Rendering & Culling", section_flags)) {
        const auto& s = input.render_stats;
        ImGui::Text("Viewport: %u x %u", input.viewport_width, input.viewport_height);
        ImGui::Text("Submitted: %u meshes, %u sprites", s.meshes_submitted, s.sprites_submitted);

        constexpr ImGuiTableFlags table_flags =
            ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg;
        if (ImGui::BeginTable("CullingStats", 3, table_flags)) {
            ImGui::TableSetupColumn("Pass");
            ImGui::TableSetupColumn("Drawn");
            ImGui::TableSetupColumn("Culled");
            ImGui::TableHeadersRow();

            draw_pass_stat_row("GBuffer", s.gbuffer_draws, s.gbuffer_culled);
            draw_pass_stat_row("Transparent", s.transparent_draws, s.transparent_culled);
            draw_pass_stat_row("Shadow", s.shadow_draws, s.shadow_culled);
            draw_pass_stat_row("Sprites", s.sprites_drawn, s.sprites_culled);
            ImGui::EndTable();
        }
    }

    if (ImGui::CollapsingHeader("Scene & Device", section_flags)) {
        ImGui::Text("Entities: %zu", input.entity_count);
        ImGui::Text("Mode: %s", input.playing ? "Playing" : "Editing");
        ImGui::Text("Camera: %s", input.using_primary_cam ? "Primary" : "Editor");
        ImGui::Text("Cam Pos: (%.2f, %.2f, %.2f)",
                    input.camera_position.x, input.camera_position.y, input.camera_position.z);
        ImGui::Text("Max Anisotropy: %.0fx", input.max_anisotropy);
        if (input.show_grid != nullptr) {
            ImGui::Checkbox("Show Editor Grid", input.show_grid);
        }
        if (input.show_debug_lines != nullptr) {
            ImGui::Checkbox("Show Debug Lines", input.show_debug_lines);
            if (*input.show_debug_lines && input.debug_draw_options != nullptr) {
                ImGui::Indent();
                ImGui::Checkbox("Selected Only", &input.debug_draw_options->selected_only);
                ImGui::Checkbox("Colliders 3D", &input.debug_draw_options->colliders_3d);
                ImGui::Checkbox("Colliders 2D", &input.debug_draw_options->colliders_2d);
                ImGui::Checkbox("Mesh AABBs", &input.debug_draw_options->mesh_aabbs);
                ImGui::Checkbox("Lights", &input.debug_draw_options->lights);
                ImGui::Checkbox("Cameras", &input.debug_draw_options->cameras);
                ImGui::Checkbox("Audio Sources", &input.debug_draw_options->audio_sources);
                ImGui::Checkbox("Selected Axes", &input.debug_draw_options->selected_axes);
                ImGui::Unindent();
            }
        }
    }

    ImGui::End();
}

} // namespace editor
