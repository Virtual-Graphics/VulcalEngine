#include "vulcal_editor/ui/editor_style.h"

#include "scene/components.h"

#include <IconsLucide.h>
#include <imgui.h>

namespace editor::ui {

void apply_editor_style() {
    auto& style = ImGui::GetStyle();
    style.WindowPadding = { 10, 10 };
    style.FramePadding = { 7, 4 };
    style.ItemSpacing = { 7, 5 };
    style.ItemInnerSpacing = { 4, 4 };
    style.FrameRounding = 3;
    style.PopupRounding = 5;
    style.TabRounding = 3;
    style.GrabRounding = 2;
    style.ScrollbarSize = 11;
    style.DockingSeparatorSize = 3;
    style.ColorMarkerSize = 2;
    style.DisabledAlpha = 0.52f;

    const ImVec4 chrome{ 0.095f, 0.103f, 0.12f, 1 };
    const ImVec4 panel{ 0.145f, 0.155f, 0.175f, 1 };
    const ImVec4 raised{ 0.21f, 0.225f, 0.255f, 1 };
    const ImVec4 hover{ 0.26f, 0.30f, 0.36f, 1 };
    const ImVec4 accent{ 0.36f, 0.65f, 1.0f, 1 };
    const ImVec4 active{ 0.15f, 0.36f, 0.65f, 1 };
    auto& c = style.Colors;
    c[ImGuiCol_Text] = { 0.91f, 0.93f, 0.96f, 1 };
    c[ImGuiCol_TextDisabled] = { 0.62f, 0.66f, 0.72f, 1 };
    c[ImGuiCol_WindowBg] = panel;
    c[ImGuiCol_PopupBg] = { 0.165f, 0.175f, 0.195f, 1 };
    c[ImGuiCol_MenuBarBg] = c[ImGuiCol_TitleBg] = c[ImGuiCol_TitleBgActive] = chrome;
    c[ImGuiCol_Border] = c[ImGuiCol_Separator] = { 0.255f, 0.27f, 0.30f, 1 };
    c[ImGuiCol_Tab] = c[ImGuiCol_TabDimmed] = chrome;
    c[ImGuiCol_TabDimmedSelected] = panel;
    c[ImGuiCol_TabSelected] = raised;
    c[ImGuiCol_TabSelectedOverline] = accent;
    c[ImGuiCol_TabHovered] = hover;
    c[ImGuiCol_FrameBg] = { 0.087f, 0.095f, 0.115f, 1 };
    c[ImGuiCol_FrameBgHovered] = { 0.18f, 0.22f, 0.28f, 1 };
    c[ImGuiCol_FrameBgActive] = { 0.17f, 0.27f, 0.40f, 1 };
    c[ImGuiCol_Button] = raised;
    c[ImGuiCol_Header] = { 0.17f, 0.31f, 0.49f, 1 };
    c[ImGuiCol_HeaderHovered] = c[ImGuiCol_ButtonHovered] = hover;
    c[ImGuiCol_HeaderActive] = c[ImGuiCol_ButtonActive] = active;
    c[ImGuiCol_CheckMark] = c[ImGuiCol_SliderGrab] = c[ImGuiCol_SeparatorHovered] = accent;
    c[ImGuiCol_SliderGrabActive] = { 0.20f, 0.47f, 0.83f, 1 };
    c[ImGuiCol_ScrollbarBg] = chrome;
    c[ImGuiCol_ScrollbarGrab] = hover;
}

bool icon_button(const char* label, float size) {
    if (size <= 0.0f) size = ImGui::GetFrameHeight();
    // Center against the button edges, not the smaller padded text area.
    ImGui::PushStyleVarX(ImGuiStyleVar_FramePadding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, { 0.5f, 0.5f });
    auto* draw = ImGui::GetWindowDrawList();
    draw->PushDrawFlag(ImDrawFlags_TextNoPixelSnap, true);
    const bool clicked = ImGui::Button(label, { size, size });
    draw->PopDrawFlag();
    ImGui::PopStyleVar(2);
    return clicked;
}

const char* component_icon(std::type_index type) {
    using namespace vulcal::scene;
    if (type == typeid(TransformComponent)) return ICON_LC_MOVE;
    if (type == typeid(CameraComponent)) return ICON_LC_CAMERA;
    if (type == typeid(LightComponent)) return ICON_LC_SUN;
    if (type == typeid(EnvironmentComponent)) return ICON_LC_GLOBE;
    if (type == typeid(MeshRendererComponent)) return ICON_LC_BOX;
    if (type == typeid(SpriteRendererComponent)) return ICON_LC_IMAGE;
    if (type == typeid(ScriptComponent)) return ICON_LC_FILE_CODE;
    return ICON_LC_COMPONENT;
}

} // namespace editor::ui
