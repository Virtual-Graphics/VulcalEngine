#pragma once

#include <functional>
#include <vector>

struct SDL_Window;

namespace vulchovy::render {
class Renderer;
struct DebugDrawData;
namespace fg {
class FrameGraph;
class Blackboard;
struct ImageHandle;
}
}

namespace editor {

class EditorContext;

// Low-level render extension. These resources and graph handles are borrowed
// for just this graph. Declare every image read by the subsequent ImGui pass.
struct EditorRenderFrame {
    vulchovy::render::Renderer& renderer_;
    vulchovy::render::fg::FrameGraph& graph_;
    vulchovy::render::fg::Blackboard& blackboard_;
    const vulchovy::render::DebugDrawData& debug_;
    std::vector<vulchovy::render::fg::ImageHandle>& sampled_;
};

struct FrameHooks {
    std::function<void(const EditorContext&)> begin_;
    // Inline controls between the menus and the document title, with remaining width in pixels.
    std::function<void(const EditorContext&, float)> menu_bar_;
    // Non-workspace tools, drawn after docked windows and before operator dialogs.
    std::function<void(const EditorContext&)> tool_windows_;
    // Runs after windows and modals. Return true to suppress global shortcuts.
    std::function<bool(const EditorContext&, float, SDL_Window*)> input_;
    std::function<void(const EditorContext&, EditorRenderFrame&)> render_;
    std::function<void(const EditorContext&, vulchovy::render::Renderer&)> after_render_;
};

} // namespace editor
