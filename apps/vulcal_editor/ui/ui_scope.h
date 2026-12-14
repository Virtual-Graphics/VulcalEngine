#pragma once

namespace editor::ui {

// Match ImGui stacks even when a plugin drawer throws.
template<typename Cleanup>
struct ScopeExit {
    explicit ScopeExit(Cleanup cleanup) : cleanup_(cleanup) {}
    ScopeExit(const ScopeExit&) = delete;
    ScopeExit& operator=(const ScopeExit&) = delete;
    Cleanup cleanup_;
    ~ScopeExit() { cleanup_(); }
};

} // namespace editor::ui
