#include "vulcal_editor/panels/viewport_panel.h"
#include "base/input.h"
#include "base/logger.h"
#include "base/math.h"
#include "base/path_utils.h"
#include "base/string_utils.h"
#include "common/imgui/imgui_renderer.h"
#include "rhi/device.h"
#include "scene/components.h"
#include "vulcal_editor/editor_actions.h"
#include "vulcal_editor/editor_context.h"
#include "vulcal_editor/panels/asset_browser_panel.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <glm/gtc/type_ptr.hpp>
#include <IconsLucide.h>
#include <imgui.h>
#include <ImGuizmo.h>
#include <stdexcept>

namespace editor {
namespace {

bool draw_floating_gizmo_toolbar(const ImVec2& image_min, GizmoOperation& op, GizmoMode& mode) {
    constexpr float kPadX = 6.0f;
    constexpr float kPadY = 5.0f;
    constexpr float kBtn  = 28.0f;
    constexpr float kGap  = 3.0f;
    constexpr float kSep  = 9.0f;
    constexpr float kIconSize = 16.0f;
    constexpr float kPillW = kPadX * 2.0f + kBtn * 5.0f + kGap * 3.0f + kSep;
    constexpr float kPillH = kPadY * 2.0f + kBtn;

    const ImVec2 pill_min{ image_min.x + 12.0f, image_min.y + 12.0f };
    const ImVec2 pill_max{ pill_min.x + kPillW, pill_min.y + kPillH };

    ImDrawList* draw_list = ImGui::GetWindowDrawList();
    draw_list->AddRectFilled(pill_min, pill_max, IM_COL32(22, 24, 29, 215), 9.0f);
    draw_list->AddRect(pill_min, pill_max, IM_COL32(255, 255, 255, 34), 9.0f, 0, 1.0f);

    float cursor_x = pill_min.x + kPadX;
    const float cursor_y = pill_min.y + kPadY;
    ImFont* font = ImGui::GetFont();

    const auto draw_button = [&](const char* id, const char* tooltip, const char* icon_utf8, bool active) {
        const ImVec2 b_min{ cursor_x, cursor_y };
        const ImVec2 b_max{ b_min.x + kBtn, b_min.y + kBtn };
        ImGui::SetCursorScreenPos(b_min);
        const bool clicked = ImGui::InvisibleButton(id, ImVec2{ kBtn, kBtn });
        const bool hovered = ImGui::IsItemHovered();
        if (hovered) {
            ImGui::SetTooltip("%s", tooltip);
        }
        if (active) {
            draw_list->AddRectFilled(b_min, b_max, IM_COL32(59, 130, 246, 225), 6.0f);
        } else if (hovered) {
            draw_list->AddRectFilled(b_min, b_max, IM_COL32(255, 255, 255, 30), 6.0f);
        }
        const ImU32 icon_col = active
            ? IM_COL32(255, 255, 255, 255)
            : (hovered ? IM_COL32(240, 244, 250, 245) : IM_COL32(188, 195, 208, 225));
        ImWchar cp = 0;
        if ((static_cast<unsigned char>(icon_utf8[0]) & 0xF0u) == 0xE0u) {
            cp = ((static_cast<ImWchar>(icon_utf8[0]) & 0x0Fu) << 12) |
                 ((static_cast<ImWchar>(icon_utf8[1]) & 0x3Fu) << 6) |
                 (static_cast<ImWchar>(icon_utf8[2]) & 0x3Fu);
        }
        ImVec2 icon_pos{ b_min.x + kBtn * 0.5f, b_min.y + kBtn * 0.5f };
        if (ImFontBaked* baked = font->GetFontBaked(kIconSize)) {
            if (const ImFontGlyph* glyph = baked->FindGlyphNoFallback(cp)) {
                const float scale = kIconSize / baked->Size;
                icon_pos.x = std::round(b_min.x + (kBtn - (glyph->X0 + glyph->X1) * scale) * 0.5f);
                icon_pos.y = std::round(b_min.y + (kBtn - (glyph->Y0 + glyph->Y1) * scale) * 0.5f);
            }
        }
        draw_list->AddText(font, kIconSize, icon_pos, icon_col, icon_utf8);
        cursor_x += kBtn;
        return clicked;
    };

    if (draw_button("##gizmo_select", "Select (Q)", ICON_LC_MOUSE_POINTER, op == GizmoOperation::None)) {
        op = GizmoOperation::None;
    }
    cursor_x += kGap;
    if (draw_button("##gizmo_move", "Move (W)", ICON_LC_MOVE, op == GizmoOperation::Translate)) {
        op = GizmoOperation::Translate;
    }
    cursor_x += kGap;
    if (draw_button("##gizmo_rotate", "Rotate (E)", ICON_LC_ROTATE_CW, op == GizmoOperation::Rotate)) {
        op = GizmoOperation::Rotate;
    }
    cursor_x += kGap;
    if (draw_button("##gizmo_scale", "Scale (R)", ICON_LC_SCALING, op == GizmoOperation::Scale)) {
        op = GizmoOperation::Scale;
    }

    const float sep_x = cursor_x + kSep * 0.5f;
    draw_list->AddLine({ sep_x, pill_min.y + 8.0f }, { sep_x, pill_max.y - 8.0f },
                       IM_COL32(255, 255, 255, 36), 1.0f);
    cursor_x += kSep;

    const char* mode_icon = mode == GizmoMode::Local ? ICON_LC_BOX : ICON_LC_GLOBE;
    const char* mode_tip = mode == GizmoMode::Local
        ? "Space: Local (click for World)"
        : "Space: World (click for Local)";
    if (draw_button("##gizmo_space", mode_tip, mode_icon, false)) {
        mode = mode == GizmoMode::Local ? GizmoMode::World : GizmoMode::Local;
    }

    return ImGui::IsMouseHoveringRect(pill_min, pill_max);
}

} // namespace

void ViewportPanel::draw(bool& open, vulchovy::rhi::Device& device, apps::ImGuiRenderer& renderer,
                         EditorContext* context, EditorActions* actions) {
    const auto& limits = device.limits();
    visible_          = false;
    focused_          = false;
    camera_requested_ = false;
    if (!open) {
        release_camera();
        pending_pick_.reset();
        return;
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{ 0.0f, 0.0f });
    if (ImGui::Begin("Viewport", &open, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        const auto size = ImGui::GetContentRegionAvail();
        if (size.x >= 1.0f && size.y >= 1.0f) {
            const auto scale  = ImGui::GetIO().DisplayFramebufferScale;
            const auto pixels = [](float value, std::uint32_t maximum) {
                return static_cast<std::uint32_t>(std::clamp(std::round(value), 1.0f, static_cast<float>(maximum)));
            };
            const auto width  = pixels(size.x * scale.x, limits.max_render_target_width);
            const auto height = pixels(size.y * scale.y, limits.max_render_target_height);
            if (target_) {
                target_->resize(width, height);
            } else {
                target_.emplace(device, vulchovy::render::RenderTarget::Spec{ .width = width, .height = height, .sample_color = true, .sample_depth = true });
            }
            const bool bottom_left = renderer.texture_origin_bottom_left();
            ImGui::Image(renderer.texture_ref(*target_->sampled_color_view()), size, { 0.0f, bottom_left ? 1.0f : 0.0f }, { 1.0f, bottom_left ? 0.0f : 1.0f });
            if (context != nullptr && !context->playing() && actions != nullptr && ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(AssetBrowserPanel::kAssetDragPayload)) {
                    const auto dropped = base::path_from_utf8(std::string_view(static_cast<const char*>(payload->Data)));
                    const auto ext     = base::lowercase_extension(dropped);
                    if (ext == ".gltf" || ext == ".glb" || ext == ".fbx") {
                        actions->run_guarded([&] { actions->import_model_asset(dropped); });
                    } else if (ext == ".vscene") {
                        actions->run_guarded([&] { actions->open_scene(dropped); });
                    }
                }
                ImGui::EndDragDropTarget();
            }
            const auto image_min     = ImGui::GetItemRectMin();
            const bool clicked_left  = ImGui::IsItemClicked(ImGuiMouseButton_Left);
            const bool clicked_right = ImGui::IsItemClicked(ImGuiMouseButton_Right);
            if (clicked_left || clicked_right) {
                ImGui::SetWindowFocus();
            }

            bool gizmo_blocking_pick = false;
            if (context != nullptr && !context->playing() && !controlling_camera() &&
                gizmo_op_ != GizmoOperation::None && context->has_scene()) {
                auto selected = context->selected_entity();
                if (selected && selected.has_component<vulcal::scene::TransformComponent>()) {
                    ImGuizmo::OPERATION imguizmo_op = ImGuizmo::TRANSLATE;
                    float snap_values[3]{ 0.5f, 0.5f, 0.5f };
                    switch (gizmo_op_) {
                        case GizmoOperation::Translate:
                            imguizmo_op = ImGuizmo::TRANSLATE;
                            break;
                        case GizmoOperation::Rotate:
                            imguizmo_op    = ImGuizmo::ROTATE;
                            snap_values[0] = 15.0f;
                            break;
                        case GizmoOperation::Scale:
                            imguizmo_op    = ImGuizmo::SCALE;
                            snap_values[0] = snap_values[1] = snap_values[2] = 0.1f;
                            break;
                        case GizmoOperation::None:
                            break;
                    }
                    const ImGuizmo::MODE imguizmo_mode =
                        gizmo_mode_ == GizmoMode::Local ? ImGuizmo::LOCAL : ImGuizmo::WORLD;

                    const bool snap = base::Input::is_key_down(base::Key::LeftCtrl) ||
                                      base::Input::is_key_down(base::Key::RightCtrl);
                    const auto cam   = camera_.data(static_cast<float>(width) / static_cast<float>(height));
                    auto transform   = selected.get_component<vulcal::scene::TransformComponent>();
                    const auto parent = selected.parent();
                    const glm::mat4 parent_world = parent ? parent.world_transform() : glm::mat4(1.0f);
                    glm::mat4 model  = parent_world * transform.matrix();

                    ImGuizmo::SetOrthographic(false);
                    ImGuizmo::SetDrawlist();
                    ImGuizmo::SetRect(image_min.x, image_min.y, size.x, size.y);

                    const bool manipulated = ImGuizmo::Manipulate(
                        glm::value_ptr(cam.view_), glm::value_ptr(cam.projection_),
                        imguizmo_op, imguizmo_mode, glm::value_ptr(model), nullptr,
                        snap ? snap_values : nullptr);
                    gizmo_blocking_pick = ImGuizmo::IsOver() || ImGuizmo::IsUsing();

                    if (manipulated && ImGuizmo::IsUsing()) {
                        const glm::mat4 local_model = parent ? glm::inverse(parent_world) * model : model;
                        if (const auto decomposed = base::math::decompose_trs(local_model)) {
                            if (gizmo_op_ == GizmoOperation::Translate) {
                                transform.translation_ = decomposed->translation_;
                            } else if (gizmo_op_ == GizmoOperation::Rotate) {
                                transform.rotation_ = decomposed->rotation_;
                            } else if (gizmo_op_ == GizmoOperation::Scale) {
                                transform.scale_ = decomposed->scale_;
                            }
                            context->set_component(selected, transform);
                        }
                    }
                }
            }

            bool toolbar_hovered = false;
            if (context != nullptr && !context->playing() && !controlling_camera()) {
                toolbar_hovered = draw_floating_gizmo_toolbar(image_min, gizmo_op_, gizmo_mode_);
            }

            if (clicked_left && !controlling_camera() && !gizmo_blocking_pick && !toolbar_hovered) {
                const auto mouse     = ImGui::GetIO().MousePos;
                const auto clamp_px  = [](float value, std::uint32_t extent) {
                    const auto max_coord = extent > 0 ? static_cast<float>(extent - 1) : 0.0f;
                    return static_cast<std::uint32_t>(std::clamp(std::floor(value), 0.0f, max_coord));
                };
                const auto px = clamp_px((mouse.x - image_min.x) * scale.x, width);
                auto py       = clamp_px((mouse.y - image_min.y) * scale.y, height);
                if (bottom_left && height > 0) {
                    py = (height - 1) - py;
                }
                pending_pick_ = vulchovy::render::PickRequest{ px, py };
            }
            camera_requested_ = clicked_right;
            visible_          = true;
        }
        focused_ = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    }
    ImGui::End();
    ImGui::PopStyleVar();
    if (!visible_) release_camera();
}

void ViewportPanel::update_camera(float seconds, SDL_Window* window) {
    const bool focused    = (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0;
    const bool popup      = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
    const bool escape     = base::Input::is_key_down(base::Key::Escape);
    const bool right_down = base::Input::is_mouse_button_down(base::MouseButton::Right);
    if (controlling_camera() && (!right_down || escape || !focused || !visible_ || !focused_ || popup || captured_window_ != window)) {
        release_camera();
    }

    bool started = false;
    if (!controlling_camera() && camera_requested_ && right_down && focused && !escape && !popup) {
        const auto [x, y] = base::Input::mouse_position();
        saved_mouse_x_    = x;
        saved_mouse_y_    = y;
        if (SDL_SetWindowRelativeMouseMode(window, true)) {
            captured_window_ = window;
            started          = true;
            ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
            SDL_HideCursor();
            base::log::debug("[editor] Editor camera control started");
        } else {
            base::log::warn("[editor] Could not capture editor camera mouse: {}", SDL_GetError());
        }
    }
    if (!controlling_camera()) { 
        return;
    }
    camera_.update_from_input(seconds, started);
    ImGui::SetMouseCursor(ImGuiMouseCursor_None);
}

void ViewportPanel::release_camera() {
    if (!controlling_camera()) { 
        return;
    }
    SDL_SetWindowRelativeMouseMode(captured_window_, false);
    if ((SDL_GetWindowFlags(captured_window_) & SDL_WINDOW_INPUT_FOCUS) != 0) {
        SDL_WarpMouseInWindow(captured_window_, saved_mouse_x_, saved_mouse_y_);
    }
    SDL_ShowCursor();
    ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
    captured_window_ = nullptr;
    base::log::debug("[editor] Editor camera control released");
}

void ViewportPanel::release_resources() {
    release_camera();
    target_.reset();
    pending_pick_.reset();
    visible_ = focused_ = camera_requested_ = false;
}

std::optional<vulchovy::render::PickRequest> ViewportPanel::take_pick_request() {
    auto req = pending_pick_;
    pending_pick_.reset();
    return req;
}

float ViewportPanel::aspect() const {
    if (!target_) { 
        throw std::logic_error("Viewport has no render target");
    }
    const auto& output = target_->attachments();
    return static_cast<float>(output.width) / static_cast<float>(output.height);
}

vulchovy::render::CameraData ViewportPanel::camera_data() const { return camera_.data(aspect()); }

} // namespace editor
