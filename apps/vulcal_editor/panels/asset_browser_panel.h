#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace editor {

class EditorActions;
class EditorContext;

class AssetBrowserPanel {
public:
    static constexpr const char* kAssetDragPayload = "VULCAL_ASSET_PATH";

    void draw(EditorContext& context, bool& open, EditorActions* actions = nullptr);
    void invalidate() noexcept { dirty_ = true; }

private:
    struct Entry {
        std::filesystem::path path;
        std::string name;
        std::string ext;
        bool is_directory = false;
    };

    enum class PromptMode {
        None,
        NewFolder,
        NewScript,
        NewScene,
        Rename,
    };

    void refresh_entries();
    void draw_directory_tree(const std::filesystem::path& dir);
    void draw_grid(EditorContext& context, EditorActions* actions);
    void draw_prompt_popup(EditorContext& context, EditorActions* actions);

    std::filesystem::path root_dir_;
    std::filesystem::path current_dir_;
    std::filesystem::path selected_path_;
    std::vector<Entry> entries_;
    bool dirty_ = true;

    PromptMode prompt_mode_ = PromptMode::None;
    std::filesystem::path prompt_target_;
    char prompt_buffer_[256]{};
    bool open_prompt_popup_ = false;
};

} // namespace editor
