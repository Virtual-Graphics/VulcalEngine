#include "vulcal_editor/panels/asset_browser_panel.h"

#include "base/path_utils.h"
#include "base/string_utils.h"
#include "scene/scene.h"
#include "scene/scene_serializer.h"
#include "vulcal_editor/editor_actions.h"
#include "vulcal_editor/editor_context.h"

#include <IconsLucide.h>
#include <algorithm>
#include <cstring>
#include <fstream>
#include <imgui.h>
#include <system_error>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <shellapi.h>
#endif

namespace editor {
namespace {

struct AssetVisual {
    const char* icon;
    ImU32 color;
};

AssetVisual visual_for_entry(bool is_dir, const std::string& ext) {
    if (is_dir) return { ICON_LC_FOLDER, IM_COL32(235, 190, 85, 255) };
    if (ext == ".vscene") return { ICON_LC_LAYERS, IM_COL32(110, 195, 255, 255) };
    if (ext == ".gltf" || ext == ".glb" || ext == ".fbx" || ext == ".obj")
        return { ICON_LC_BOX, IM_COL32(130, 215, 150, 255) };
    if (ext == ".vmat") return { ICON_LC_PALETTE, IM_COL32(225, 140, 235, 255) };
    if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" ||
        ext == ".tga" || ext == ".dds" || ext == ".hdr" || ext == ".exr")
        return { ICON_LC_IMAGE, IM_COL32(240, 145, 110, 255) };
    if (ext == ".wav" || ext == ".mp3" || ext == ".ogg" || ext == ".flac")
        return { ICON_LC_MUSIC, IM_COL32(245, 200, 95, 255) };
    if (ext == ".lua") return { ICON_LC_FILE_CODE, IM_COL32(105, 175, 255, 255) };
    return { ICON_LC_FILE, IM_COL32(180, 185, 195, 255) };
}

bool is_model_ext(const std::string& ext) {
    return ext == ".gltf" || ext == ".glb" || ext == ".fbx";
}

bool is_sub_path(const std::filesystem::path& path, const std::filesystem::path& root) {
    std::error_code ec;
    const auto rel = std::filesystem::relative(path, root, ec);
    return !ec && !rel.empty() && rel.native()[0] != '.';
}

void reveal_in_explorer(const std::filesystem::path& path) {
#if defined(_WIN32)
    std::error_code ec;
    if (std::filesystem::is_directory(path, ec)) {
        ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    } else {
        const std::wstring arg = L"/select,\"" + path.wstring() + L"\"";
        ShellExecuteW(nullptr, L"open", L"explorer.exe", arg.c_str(), nullptr, SW_SHOWNORMAL);
    }
#else
    (void)path;
#endif
}

std::filesystem::path make_unique_path(const std::filesystem::path& dir, const std::string& stem, const std::string& ext) {
    std::error_code ec;
    auto candidate = dir / (stem + ext);
    if (!std::filesystem::exists(candidate, ec)) return candidate;
    for (int i = 1; i < 1000; ++i) {
        candidate = dir / (stem + "_" + std::to_string(i) + ext);
        if (!std::filesystem::exists(candidate, ec)) return candidate;
    }
    return candidate;
}

} // namespace

void AssetBrowserPanel::refresh_entries() {
    entries_.clear();
    dirty_ = false;
    if (current_dir_.empty()) return;

    std::error_code ec;
    if (!std::filesystem::is_directory(current_dir_, ec)) return;

    for (const auto& dir_entry: std::filesystem::directory_iterator(current_dir_, ec)) {
        if (ec) break;
        const auto& path = dir_entry.path();
        const bool is_dir = dir_entry.is_directory(ec);
        const std::string ext = is_dir ? std::string{} : base::lowercase_extension(path);
        if (!is_dir && ext == ".meta") continue;

        entries_.push_back(Entry{
            .path         = path,
            .name         = base::path_to_utf8(path.filename()),
            .ext          = ext,
            .is_directory = is_dir,
        });
    }

    std::sort(entries_.begin(), entries_.end(), [](const Entry& a, const Entry& b) {
        if (a.is_directory != b.is_directory) return a.is_directory > b.is_directory;
        return base::to_lower(a.name) < base::to_lower(b.name);
    });
}

void AssetBrowserPanel::draw_directory_tree(const std::filesystem::path& dir) {
    std::error_code ec;
    std::vector<std::filesystem::path> subdirs;
    for (const auto& item: std::filesystem::directory_iterator(dir, ec)) {
        if (item.is_directory(ec)) subdirs.push_back(item.path());
    }
    std::sort(subdirs.begin(), subdirs.end(), [](const auto& a, const auto& b) {
        return base::to_lower(base::path_to_utf8(a.filename())) < base::to_lower(base::path_to_utf8(b.filename()));
    });

    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_OpenOnArrow;
    if (dir == root_dir_) flags |= ImGuiTreeNodeFlags_DefaultOpen;
    if (dir == current_dir_) flags |= ImGuiTreeNodeFlags_Selected;
    if (subdirs.empty()) flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;

    const std::string label = std::string(ICON_LC_FOLDER " ") + base::path_to_utf8(dir.filename());
    const std::string id    = base::path_to_utf8(dir);
    ImGui::PushID(id.c_str());
    const auto& style = ImGui::GetStyle();
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2{ style.FramePadding.x, style.FramePadding.y + 2.0f });
    const bool opened = ImGui::TreeNodeEx(label.c_str(), flags | ImGuiTreeNodeFlags_FramePadding);
    ImGui::PopStyleVar();
    if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
        current_dir_ = dir;
        dirty_       = true;
    }
    if (opened && !subdirs.empty()) {
        for (const auto& sub: subdirs) {
            draw_directory_tree(sub);
        }
        ImGui::TreePop();
    }
    ImGui::PopID();
}

void AssetBrowserPanel::draw_prompt_popup(EditorContext& context, EditorActions* actions) {
    if (open_prompt_popup_) {
        ImGui::OpenPopup("AssetBrowserPrompt");
        open_prompt_popup_ = false;
    }
    if (!ImGui::BeginPopupModal("AssetBrowserPrompt", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }

    const char* title = "Name";
    switch (prompt_mode_) {
        case PromptMode::NewFolder: title = "New Folder Name"; break;
        case PromptMode::NewScript: title = "New Lua Script Name"; break;
        case PromptMode::NewScene:  title = "New Scene Name"; break;
        case PromptMode::Rename:    title = "Rename Asset"; break;
        case PromptMode::None:      break;
    }
    ImGui::TextUnformatted(title);
    if (ImGui::IsWindowAppearing()) {
        ImGui::SetKeyboardFocusHere();
    }
    const bool submit = ImGui::InputText("##PromptName", prompt_buffer_, sizeof(prompt_buffer_),
                                         ImGuiInputTextFlags_EnterReturnsTrue);
    const bool cancel = ImGui::IsKeyPressed(ImGuiKey_Escape);

    if (ImGui::Button("OK", ImVec2(90, 0)) || submit) {
        const std::string input = prompt_buffer_;
        if (!input.empty()) {
            const auto run_op = [&] {
                std::error_code ec;
                switch (prompt_mode_) {
                    case PromptMode::NewFolder: {
                        std::filesystem::create_directory(current_dir_ / base::path_from_utf8(input), ec);
                        break;
                    }
                    case PromptMode::NewScript: {
                        auto filename = base::path_from_utf8(input);
                        if (base::lowercase_extension(filename) != ".lua") filename += ".lua";
                        const auto target = current_dir_ / filename;
                        std::ofstream out(target, std::ios::binary);
                        out << "function on_create()\nend\n\nfunction on_update(dt)\nend\n";
                        break;
                    }
                    case PromptMode::NewScene: {
                        auto filename = base::path_from_utf8(input);
                        if (base::lowercase_extension(filename) != ".vscene") filename += ".vscene";
                        const auto target = current_dir_ / filename;
                        vulcal::scene::Scene blank;
                        vulcal::scene::SceneSerializer::serialize(blank, target, context.schema());
                        break;
                    }
                    case PromptMode::Rename: {
                        if (!prompt_target_.empty() && std::filesystem::exists(prompt_target_, ec)) {
                            const auto dst = prompt_target_.parent_path() / base::path_from_utf8(input);
                            std::filesystem::rename(prompt_target_, dst, ec);
                            const auto src_meta = prompt_target_.string() + ".meta";
                            const auto dst_meta = dst.string() + ".meta";
                            if (!ec && std::filesystem::exists(src_meta, ec)) {
                                std::filesystem::rename(src_meta, dst_meta, ec);
                            }
                            if (selected_path_ == prompt_target_) selected_path_ = dst;
                        }
                        break;
                    }
                    case PromptMode::None:
                        break;
                }
            };
            if (actions) actions->run_guarded(run_op);
            else run_op();
            dirty_ = true;
        }
        prompt_mode_ = PromptMode::None;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(90, 0)) || cancel) {
        prompt_mode_ = PromptMode::None;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void AssetBrowserPanel::draw_grid(EditorContext& context, EditorActions* actions) {
    constexpr float kTileWidth  = 86.0f;
    constexpr float kTileHeight = 96.0f;
    constexpr float kIconSize   = 34.0f;
    constexpr float kPadding    = 10.0f;

    const float avail_w = ImGui::GetContentRegionAvail().x;
    const int columns   = std::max(1, static_cast<int>((avail_w + kPadding) / (kTileWidth + kPadding)));

    std::filesystem::path pending_open_dir;
    std::filesystem::path pending_delete;
    bool hovered_any_item = false;

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2{ kPadding, kPadding });
    if (ImGui::BeginTable("AssetGridTable", columns)) {
        for (std::size_t i = 0; i < entries_.size(); ++i) {
            const auto& entry = entries_[i];
            ImGui::TableNextColumn();
            ImGui::PushID(static_cast<int>(i));

            const ImVec2 pos = ImGui::GetCursorScreenPos();
            const ImVec2 size{ kTileWidth, kTileHeight };
            const bool clicked = ImGui::InvisibleButton("##tile", size);
            const bool hovered = ImGui::IsItemHovered();
            const bool double_clicked = hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
            const bool selected = (selected_path_ == entry.path);
            hovered_any_item |= hovered;

            if (clicked) {
                selected_path_ = entry.path;
            }
            if (double_clicked) {
                if (entry.is_directory) {
                    pending_open_dir = entry.path;
                } else if (!context.playing() && actions) {
                    if (entry.ext == ".vscene") {
                        actions->run_guarded([&] { actions->open_scene(entry.path); });
                    } else if (is_model_ext(entry.ext)) {
                        actions->run_guarded([&] { actions->import_model_asset(entry.path); });
                    }
                }
            }

            if (!entry.is_directory && ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
                const std::string utf8 = base::path_to_utf8(entry.path);
                ImGui::SetDragDropPayload(kAssetDragPayload, utf8.c_str(), utf8.size() + 1);
                const auto vis = visual_for_entry(false, entry.ext);
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(vis.color), "%s", vis.icon);
                ImGui::SameLine();
                ImGui::TextUnformatted(entry.name.c_str());
                ImGui::EndDragDropSource();
            }

            if (ImGui::BeginPopupContextItem("AssetItemMenu")) {
                selected_path_ = entry.path;
                if (entry.is_directory) {
                    if (ImGui::MenuItem("Open")) pending_open_dir = entry.path;
                } else if (entry.ext == ".vscene") {
                    if (ImGui::MenuItem("Open Scene", nullptr, false, !context.playing() && actions != nullptr)) {
                        actions->run_guarded([&] { actions->open_scene(entry.path); });
                    }
                } else if (is_model_ext(entry.ext)) {
                    if (ImGui::MenuItem("Import & Instantiate", nullptr, false, !context.playing() && actions != nullptr)) {
                        actions->run_guarded([&] { actions->import_model_asset(entry.path); });
                    }
                }
                if (ImGui::MenuItem("Rename...")) {
                    prompt_mode_   = PromptMode::Rename;
                    prompt_target_ = entry.path;
                    std::snprintf(prompt_buffer_, sizeof(prompt_buffer_), "%s", entry.name.c_str());
                    open_prompt_popup_ = true;
                }
                if (ImGui::MenuItem("Delete")) {
                    pending_delete = entry.path;
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Show in Explorer")) {
                    reveal_in_explorer(entry.path);
                }
                ImGui::EndPopup();
            }

            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 rect_max{ pos.x + size.x, pos.y + size.y };
            if (selected) {
                dl->AddRectFilled(pos, rect_max, IM_COL32(59, 130, 246, 70), 2.0f);
                dl->AddRect(pos, rect_max, IM_COL32(96, 165, 250, 210), 2.0f, 0, 1.0f);
            } else if (hovered) {
                dl->AddRectFilled(pos, rect_max, IM_COL32(255, 255, 255, 20), 2.0f);
            }

            const auto vis     = visual_for_entry(entry.is_directory, entry.ext);
            ImFont* font       = ImGui::GetFont();
            const float box_h  = 44.0f;
            const float icon_y = pos.y + 10.0f;
            ImWchar cp         = 0;
            if ((static_cast<unsigned char>(vis.icon[0]) & 0xF0u) == 0xE0u) {
                cp = ((static_cast<ImWchar>(vis.icon[0]) & 0x0Fu) << 12) |
                     ((static_cast<ImWchar>(vis.icon[1]) & 0x3Fu) << 6) |
                     (static_cast<ImWchar>(vis.icon[2]) & 0x3Fu);
            }
            if (ImFontBaked* baked = font->GetFontBaked(kIconSize)) {
                if (const ImFontGlyph* glyph = baked->FindGlyph(cp)) {
                    const float scale = kIconSize / baked->Size;
                    const ImVec2 icon_pos{
                        std::round(pos.x + (size.x - (glyph->X0 + glyph->X1) * scale) * 0.5f),
                        std::round(icon_y + (box_h - (glyph->Y0 + glyph->Y1) * scale) * 0.5f),
                    };
                    dl->AddText(font, kIconSize, icon_pos, vis.color, vis.icon);
                }
            }

            const float text_top = pos.y + 56.0f;
            const float text_w   = size.x - 8.0f;
            const ImVec2 text_sz = font->CalcTextSizeA(ImGui::GetFontSize(), text_w, text_w, entry.name.c_str());
            const float text_x   = text_sz.x < text_w ? pos.x + (size.x - text_sz.x) * 0.5f : pos.x + 4.0f;
            dl->PushClipRect(ImVec2{ pos.x + 2.0f, text_top }, ImVec2{ pos.x + size.x - 2.0f, rect_max.y - 2.0f }, true);
            dl->AddText(font, ImGui::GetFontSize(), ImVec2{ text_x, text_top },
                        ImGui::GetColorU32(ImGuiCol_Text), entry.name.c_str(), nullptr, text_w);
            dl->PopClipRect();

            if (hovered && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                ImGui::SetTooltip("%s", entry.name.c_str());
            }

            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::PopStyleVar();

    if (!hovered_any_item && ImGui::BeginPopupContextWindow("AssetBrowserBlankMenu",
                                                           ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {
        if (ImGui::MenuItem("New Folder...")) {
            prompt_mode_ = PromptMode::NewFolder;
            const auto suggested = make_unique_path(current_dir_, "NewFolder", "");
            std::snprintf(prompt_buffer_, sizeof(prompt_buffer_), "%s", base::path_to_utf8(suggested.filename()).c_str());
            open_prompt_popup_ = true;
        }
        if (ImGui::MenuItem("New Lua Script...")) {
            prompt_mode_ = PromptMode::NewScript;
            const auto suggested = make_unique_path(current_dir_, "new_script", ".lua");
            std::snprintf(prompt_buffer_, sizeof(prompt_buffer_), "%s", base::path_to_utf8(suggested.filename()).c_str());
            open_prompt_popup_ = true;
        }
        if (ImGui::MenuItem("New Scene...")) {
            prompt_mode_ = PromptMode::NewScene;
            const auto suggested = make_unique_path(current_dir_, "new_scene", ".vscene");
            std::snprintf(prompt_buffer_, sizeof(prompt_buffer_), "%s", base::path_to_utf8(suggested.filename()).c_str());
            open_prompt_popup_ = true;
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Show in Explorer")) {
            reveal_in_explorer(current_dir_);
        }
        if (ImGui::MenuItem("Refresh")) {
            dirty_ = true;
        }
        ImGui::EndPopup();
    }

    if (!pending_open_dir.empty()) {
        current_dir_ = std::move(pending_open_dir);
        dirty_       = true;
    }
    if (!pending_delete.empty()) {
        std::error_code ec;
        std::filesystem::remove_all(pending_delete, ec);
        const auto meta = pending_delete.string() + ".meta";
        if (std::filesystem::exists(meta, ec)) {
            std::filesystem::remove(meta, ec);
        }
        if (selected_path_ == pending_delete) selected_path_.clear();
        dirty_ = true;
    }
}

void AssetBrowserPanel::draw(EditorContext& context, bool& open, EditorActions* actions) {
    if (!open) return;

    if (!ImGui::Begin("Asset Browser", &open)) {
        ImGui::End();
        return;
    }

    if (!context.has_project()) {
        ImGui::TextDisabled("Open or create a project to browse assets.");
        ImGui::End();
        return;
    }

    const auto assets_dir = context.assets_directory();
    if (root_dir_ != assets_dir) {
        root_dir_    = assets_dir;
        current_dir_ = assets_dir;
        selected_path_.clear();
        dirty_ = true;
    } else if (current_dir_.empty() || (current_dir_ != root_dir_ && !is_sub_path(current_dir_, root_dir_))) {
        current_dir_ = root_dir_;
        dirty_       = true;
    }

    if (dirty_) {
        refresh_entries();
    }

    if (ImGui::BeginTable("AssetBrowserSplit", 2, ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV)) {
        ImGui::TableSetupColumn("Folders", ImGuiTableColumnFlags_WidthFixed, 200.0f);
        ImGui::TableSetupColumn("Assets", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableNextRow();

        ImGui::TableSetColumnIndex(0);
        if (ImGui::BeginChild("AssetTreePane")) {
            std::error_code ec;
            if (std::filesystem::is_directory(root_dir_, ec)) {
                draw_directory_tree(root_dir_);
            }
        }
        ImGui::EndChild();

        ImGui::TableSetColumnIndex(1);
        if (ImGui::BeginChild("AssetGridPane")) {
            draw_grid(context, actions);
        }
        ImGui::EndChild();

        ImGui::EndTable();
    }

    draw_prompt_popup(context, actions);
    ImGui::End();
}

} // namespace editor
