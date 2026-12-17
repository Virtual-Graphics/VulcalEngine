#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>

namespace vulcal::engine {

using GameStateValue = std::variant<bool, double, std::string>;

// Lightweight in-memory key-value store owned by WorldRuntime.
// Survives scene transitions and is cleared when Play mode stops or the game exits.
class GameState {
public:
    void set(std::string key, GameStateValue value) {
        values_.insert_or_assign(std::move(key), std::move(value));
    }

    bool has(std::string_view key) const {
        return values_.find(std::string(key)) != values_.end();
    }

    std::optional<GameStateValue> get(std::string_view key) const {
        if (const auto it = values_.find(std::string(key)); it != values_.end()) {
            return it->second;
        }
        return std::nullopt;
    }

    bool erase(std::string_view key) {
        return values_.erase(std::string(key)) != 0;
    }

    void clear() noexcept { values_.clear(); }
    bool empty() const noexcept { return values_.empty(); }
    std::size_t size() const noexcept { return values_.size(); }

private:
    std::unordered_map<std::string, GameStateValue> values_;
};

} // namespace vulcal::engine
