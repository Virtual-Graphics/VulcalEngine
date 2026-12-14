#include "vulcal_editor/plugins/command_search.h"
#include "vulcal_editor/core/editor_registry.h"

#include <algorithm>
#include <ranges>

namespace editor::command_search {
namespace {

std::string lowercase(std::string_view text) {
    std::string result(text);
    for (auto& c: result) {
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    }
    return result;
}

std::string category(const EditorRegistry& registry, std::string_view id) {
    for (const auto& entry: registry.menus()) {
        if (!entry.popup_ && entry.operator_id_ == id) return entry.menu_;
    }
    const auto dot = id.find('.');
    if (dot == std::string_view::npos || dot == 0) return {};
    std::string name(id.substr(0, dot));
    if (name.front() >= 'a' && name.front() <= 'z') name.front() -= 'a' - 'A';
    return name;
}

// Prefer exact names and IDs, then phrases, then individual words across fields.
int relevance(const Match& match, std::string_view query, const std::vector<std::string_view>& words) {
    if (words.empty()) return 0;
    const auto title = lowercase(match.state_.label_);
    const auto id = lowercase(match.op_->id_);
    if (id == query || title == query) return 0;
    if (title.starts_with(query) || id.starts_with(query)) return 1;
    if (title.contains(query) || id.contains(query)) return 2;
    const auto extra = lowercase(match.category_ + " " + match.op_->label_ + " " + match.op_->description_);
    int score = 3;
    for (const auto word: words) {
        if (title.contains(word) || id.contains(word)) continue;
        if (!extra.contains(word)) return -1;
        ++score;
    }
    return score;
}

} // namespace

std::vector<Match> search(const EditorContext& context, std::string_view query) {
    const auto& registry = context.operators();
    auto text = lowercase(query);
    std::vector<std::string_view> words;
    for (auto word: std::views::split(text, ' ')) {
        if (!word.empty()) words.emplace_back(word.begin(), word.end());
    }
    std::vector<Match> matches;
    for (const auto* op: registry.operators()) {
        if (op->id_ == CommandSearchPlugin::command) continue;
        Match item{ op, operator_state(registry, context, *op), category(registry, op->id_), 0 };
        item.score_ = relevance(item, text, words);
        if (item.score_ >= 0) matches.push_back(std::move(item));
    }
    std::ranges::sort(matches, [](const Match& a, const Match& b) {
        if (a.score_ != b.score_) return a.score_ < b.score_;
        if (a.state_.enabled_ != b.state_.enabled_) return a.state_.enabled_;
        if (a.state_.label_ != b.state_.label_) return a.state_.label_ < b.state_.label_;
        return a.op_->id_ < b.op_->id_;
    });
    return matches;
}

} // namespace editor::command_search
