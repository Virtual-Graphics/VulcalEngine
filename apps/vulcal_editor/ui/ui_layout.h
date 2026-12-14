#pragma once

#include "vulcal_editor/ui/property_ui.h"
#include "vulcal_editor/operators/operator.h"

#include <vector>

namespace editor {

class EditorRegistry;
class UIActions;

// One frame, one edit target. No object or property references survive the call.
class UILayout {
public:
    using Draw = std::function<void(UILayout&)>;
    struct EditState {
        bool began_ = false;
        bool active_ = false;
        bool changed_ = false;
        bool ended_ = false;
        bool cancelled_ = false;
        // Borrowed only until the current draw is submitted to the document.
        std::vector<std::string_view> contributors_;
    };

    UILayout() = default;
    explicit UILayout(UIActions& actions);
    explicit UILayout(const vulcal::reflect::Registry& types, const EditorRegistry* registry = nullptr)
        : types_(&types), registry_(registry) {}
    UILayout(const vulcal::reflect::Registry& types, UIActions& actions);
    UILayout(const UILayout&) = delete;
    UILayout& operator=(const UILayout&) = delete;

    void label(std::string_view text);
    // Reserve space on the right for square icon buttons, independent of text length.
    void value_with_tools(std::string_view text, int buttons, const Draw& tools, float width = 0);
    void same_line();
    void hint(std::string_view text);
    void separator();
    void row(const Draw& draw, int columns = 2);
    void column(const Draw& draw);
    void group(std::string_view id, const Draw& draw);
    void enabled(bool enable, const Draw& draw);
    bool input_text(const char* id, std::string& value, float width = -1);
    bool button(const char* label, const char* tooltip = nullptr);
    bool primary_button(const char* label);
    UIActions& actions() const;
    bool action(std::string_view id, bool icon_only = false);
    template<typename Params> requires std::is_class_v<Params>
    bool action(std::string_view id, Params params, bool icon_only = false) {
        return preset_action(id, icon_only, [params = std::move(params)](const auto& registry, auto key, const auto& ctx) mutable {
            registry.execute(key, ctx, std::move(params));
        });
    }
    void custom(const std::function<bool()>& draw);

    void properties(vulcal::reflect::ValueRef object);
    void default_properties(vulcal::reflect::ValueRef object);
    void prop(vulcal::reflect::ValueRef object, std::string_view name, std::optional<vulcal::reflect::Range> range = {});
    bool changed() const { return edit_.changed_; }
    const EditState& edit_state() const { return edit_; }

private:
    friend class EditorRegistry;
    const vulcal::reflect::TypeInfo& type_of(vulcal::reflect::ValueRef object) const;
    void field(vulcal::reflect::ValueRef object, const vulcal::reflect::PropertyInfo& property,
               std::optional<vulcal::reflect::Range> range);
    void clipped_text(std::string_view text, float width, bool framed = false);
    bool preset_action(std::string_view id, bool icon_only, OperatorPreset preset);
    void next();
    void record(bool changed);

    const vulcal::reflect::Registry* types_ = nullptr;
    const EditorRegistry* registry_ = nullptr;
    UIActions* actions_ = nullptr;
    EditState edit_;
    bool in_row_ = false;
    bool in_tools_ = false;
    bool enabled_ = true;
    int row_index_ = 0;
};

} // namespace editor
