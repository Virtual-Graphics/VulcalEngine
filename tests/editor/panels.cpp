#include "vulcal_editor/core/editor_session.h"
#include "vulcal_editor/core/editor_context.h"
#include "vulcal_editor/core/editor_registry.h"
#include "vulcal_editor/plugins/entity_plugin.h"
#include "vulcal_editor/plugins/builtin_plugins.h"
#include "vulcal_editor/plugins/command_search.h"
#include "vulcal_editor/ui/ui_layout.h"
#include "vulcal_editor/panels/hierarchy_panel.h"
#include "vulcal_editor/panels/inspector_panel.h"
#include "scene/components.h"

#include <IconsLucide.h>
#include <algorithm>
#include <cstdint>
#include <gtest/gtest.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <memory>

namespace {

struct TestDrawers {
    static constexpr auto id = "test.drawers";
    std::function<void(editor::PluginRegistration&)> install_;
    void register_editor(editor::PluginRegistration& r) { install_(r); }
};

class EditorPanels : public ::testing::Test {
protected:
    void SetUp() override {
        ImGui::CreateContext();
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = { 1000.0f, 700.0f };
        io.DeltaTime = 1.0f / 60.0f;
        io.ConfigInputTrickleEventQueue = false;
        unsigned char* pixels = nullptr;
        int width = 0, height = 0;
        io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
        io.Fonts->SetTexID(ImTextureID{ 1 });
        registry_.add_plugin<editor::EntityPlugin>();
        registry_.add_plugin<editor::ComponentDrawers>();
        registry_.add_plugin<editor::HierarchyPlugin>();
        registry_.add_plugin<editor::InspectorPlugin>();
        context_.document().set_scene(std::make_unique<vulcal::scene::Scene>());
    }

    void TearDown() override { ImGui::DestroyContext(); }

    void frame() {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({ 0.0f, 0.0f });
        ImGui::SetNextWindowSize({ 300.0f, 650.0f });
        registry_.workspace().draw_window("hierarchy");
        ImGui::SetNextWindowPos({ 320.0f, 0.0f });
        ImGui::SetNextWindowSize({ 650.0f, 650.0f });
        registry_.workspace().draw_window("inspector");
        context_.document().end_edit_frame();
        registry_.draw_dialogs();
        ImGui::Render();
    }

    void click(ImVec2 position, int button = ImGuiMouseButton_Left) {
        auto& io = ImGui::GetIO();
        io.AddMousePosEvent(position.x, position.y);
        frame();
        io.AddMouseButtonEvent(button, true);
        frame();
        io.AddMouseButtonEvent(button, false);
        frame();
    }

    ImVec2 first_row() {
        const auto* window = ImGui::FindWindowByName("###window.hierarchy");
        return { window->DC.CursorStartPos.x + 50.0f, window->DC.CursorStartPos.y + ImGui::GetFontSize() * 0.5f };
    }

    void choose_popup_action(int index = 0) {
        frame();
        ASSERT_EQ(ImGui::GetCurrentContext()->OpenPopupStack.Size, 1);
        auto* popup = ImGui::GetCurrentContext()->OpenPopupStack[0].Window;
        ASSERT_NE(popup, nullptr);
        click({ popup->DC.CursorStartPos.x + 30.0f,
            popup->DC.CursorStartPos.y + ImGui::GetFontSize() * 0.5f + index * ImGui::GetTextLineHeightWithSpacing() });
    }

    void open_add_component() {
        auto* window = ImGui::FindWindowByName("###window.inspector");
        click({ window->DC.CursorStartPos.x + 40.0f, window->DC.CursorPosPrevLine.y + ImGui::GetFrameHeight() * 0.5f });
    }

    // Inspector rows, excluding the UUID text line after Name.
    ImVec2 inspector_row(int row) {
        const auto start = ImGui::FindWindowByName("###window.inspector")->DC.CursorStartPos;
        return { start.x + ImGui::GetFontSize() * 10.0f + 8.0f, start.y + ImGui::GetTextLineHeightWithSpacing() +
                                row * ImGui::GetFrameHeightWithSpacing() + ImGui::GetFrameHeight() * 0.5f };
    }

    void enter_number(ImVec2 position, const char* text) {
        auto& io = ImGui::GetIO();
        io.AddKeyEvent(ImGuiMod_Ctrl, true);
        click(position);
        io.AddKeyEvent(ImGuiKey_A, true);
        frame();
        io.AddKeyEvent(ImGuiKey_A, false);
        io.AddKeyEvent(ImGuiMod_Ctrl, false);
        io.AddInputCharactersUTF8(text);
        frame();
        io.AddKeyEvent(ImGuiKey_Enter, true);
        frame();
        io.AddKeyEvent(ImGuiKey_Enter, false);
        frame();
    }

    editor::EditorSession context_;
    editor::EditorRegistry registry_{ context_ };
};

TEST_F(EditorPanels, WorkspaceOrdersRegionsAndRecoversFromThrowingPanelCallbacks) {
    using namespace editor;
    std::string order;
    bool fail = true;
    registry_.add_plugin<TestDrawers>([&](PluginRegistration& r) {
        r.window({ "test.tools", "Test Tools" });
        r.panel({ "test.footer", "test.tools", Region::Footer, [&](UILayout&, const auto&) { order += 'F'; } });
        r.panel({ "test.content", "test.tools", Region::Content, [&](UILayout& ui, const auto&) {
            EXPECT_THROW(registry_.remove_plugin(TestDrawers::id), std::logic_error);
            order += 'C';
            if (fail) throw std::runtime_error("Panel error");
            ui.label("Ready");
        } });
        r.panel({ "test.header", "test.tools", Region::Header, [&](UILayout&, const auto&) { order += 'H'; } });
    });
    ImGui::NewFrame();
    const auto* outer = ImGui::GetCurrentWindow();
    EXPECT_THROW(registry_.workspace().draw_window("test.tools"), std::runtime_error);
    EXPECT_EQ(ImGui::GetCurrentWindow(), outer);
    ImGui::Render();
    EXPECT_EQ(order, "HC");
    fail = false;
    order.clear();
    ImGui::NewFrame();
    registry_.workspace().draw_window("test.tools");
    ImGui::Render();
    EXPECT_EQ(order, "HCF");
    EXPECT_TRUE(registry_.remove_plugin(TestDrawers::id));
}

TEST_F(EditorPanels, LeftClickSelectsEntityAndBlankClickClearsSelection) {
    auto entity = context_.scene().create_entity("Entity");
    frame();
    frame();
    click(first_row());
    EXPECT_EQ(context_.selected_entity(), entity);
    click({ 100.0f, 300.0f });
    EXPECT_FALSE(context_.selected_entity());
}

TEST_F(EditorPanels, HierarchyExtensionButtonsDoNotTriggerBlankSpaceSelectionOrMenus) {
    using namespace editor;
    const auto selected = context_.document().create_entity();
    ImVec2 button;
    bool clicked = false;
    registry_.add_plugin<TestDrawers>([&](PluginRegistration& r) {
        r.panel({ "test.footer", "hierarchy", Region::Footer, [&](UILayout& ui, const EditorContext&) {
            clicked |= ui.button("Selection tools");
            button = ImGui::GetItemRectMin();
        } });
    });
    frame();
    frame();
    click({ button.x + 6, button.y + 6 });
    EXPECT_TRUE(clicked);
    EXPECT_EQ(context_.selected_entity(), selected);
    click({ button.x + 6, button.y + 6 }, ImGuiMouseButton_Right);
    EXPECT_EQ(ImGui::GetCurrentContext()->OpenPopupStack.Size, 0);
}

TEST_F(EditorPanels, BlankContextMenuCreatesAndSelectsEntity) {
    frame();
    frame();
    click({ 100.0f, 300.0f }, ImGuiMouseButton_Right);
    choose_popup_action();
    ASSERT_TRUE(context_.selected_entity());
    EXPECT_EQ(context_.scene().registry().view<vulcal::scene::TagComponent>().size(), 1u);
}

TEST_F(EditorPanels, EntityContextMenuDeletesEntityAndClearsInspectorSelection) {
    auto entity = context_.document().create_entity();
    frame();
    frame();
    click(first_row(), ImGuiMouseButton_Right);
    choose_popup_action();
    EXPECT_FALSE(entity);
    EXPECT_FALSE(context_.selected_entity());
}

TEST_F(EditorPanels, DuplicateMenuTargetsTheClickedRowWithoutChangingSelectionOnOpen) {
    using namespace vulcal::scene;
    auto a = context_.scene().create_entity("A");
    auto b = context_.scene().create_entity("B");
    frame();
    frame();
    click(first_row());
    const auto clicked = context_.selected_entity();
    ASSERT_TRUE(clicked);
    const auto other = clicked == a ? b : a;
    context_.select(other);
    const auto revision = context_.document().scene_revision();
    click(first_row(), ImGuiMouseButton_Right);
    EXPECT_EQ(context_.selected_entity(), other);
    choose_popup_action(1);
    const auto copy = context_.selected_entity();
    ASSERT_TRUE(copy);
    EXPECT_NE(copy, clicked);
    EXPECT_EQ(copy.get_component<TagComponent>().name_, clicked.get_component<TagComponent>().name_ + " Copy");
    EXPECT_EQ(context_.document().scene_revision(), revision + 1);
}

TEST_F(EditorPanels, DuplicateNamesRemainIndependentlySelectable) {
    auto first = context_.scene().create_entity("Same##Name");
    auto second = context_.scene().create_entity("Same##Name");
    frame();
    frame();
    auto position = first_row();
    click(position);
    const auto selected = context_.selected_entity();
    ASSERT_TRUE(selected);
    position.y += ImGui::GetFrameHeightWithSpacing();
    click(position);
    EXPECT_TRUE(context_.selected_entity());
    EXPECT_NE(context_.selected_entity(), selected);
    EXPECT_TRUE(first && second);
}

TEST_F(EditorPanels, InspectorEditsNameThroughTextInput) {
    auto entity = context_.document().create_entity();
    const auto revision = context_.document().scene_revision();
    frame();
    frame();
    EXPECT_EQ(context_.document().scene_revision(), revision);
    auto* window = ImGui::FindWindowByName("###window.inspector");
    click({ window->DC.CursorStartPos.x + 40.0f, window->DC.CursorStartPos.y + ImGui::GetFrameHeight() * 0.5f });
    auto& io = ImGui::GetIO();
    io.AddKeyEvent(ImGuiMod_Ctrl, true);
    io.AddKeyEvent(ImGuiKey_A, true);
    frame();
    io.AddKeyEvent(ImGuiKey_A, false);
    io.AddKeyEvent(ImGuiMod_Ctrl, false);
    io.AddInputCharactersUTF8("Renamed entity");
    frame();
    EXPECT_EQ(entity.get_component<vulcal::scene::TagComponent>().name_, "Renamed entity");
    EXPECT_GT(context_.document().scene_revision(), revision);
}

TEST_F(EditorPanels, InspectorDragPreviewsOnceAndEscapeCancelsWithoutLosingRedo) {
    using namespace vulcal::scene;
    auto& doc = context_.document();
    const auto entity = context_.scene().create_entity();
    context_.select(entity);
    frame();
    frame();
    auto& io = ImGui::GetIO();
    const auto position = inspector_row(2);
    auto drag = [&] {
        io.AddMousePosEvent(position.x, position.y);
        frame();
        io.AddMouseButtonEvent(0, true);
        frame();
        for (int i = 1; i <= 4; ++i) {
            io.AddMousePosEvent(position.x + 10 * i, position.y);
            frame();
            EXPECT_TRUE(doc.interacting());
        }
    };
    drag();
    const auto moved = entity.get_component<TransformComponent>();
    EXPECT_GT(moved.translation_.x, 0);
    io.AddMouseButtonEvent(0, false);
    frame();
    EXPECT_EQ(doc.undo_label(), "Edit Transform");
    ASSERT_TRUE(doc.undo());
    EXPECT_EQ(entity.get_component<TransformComponent>(), TransformComponent{});
    EXPECT_FALSE(doc.can_undo());
    io.DeltaTime = 0.5f; // avoid entering numeric input on a double click
    frame();
    drag();
    io.AddKeyEvent(ImGuiKey_Escape, true);
    frame();
    io.AddKeyEvent(ImGuiKey_Escape, false);
    io.AddMousePosEvent(position.x + 50, position.y);
    frame();
    io.AddMouseButtonEvent(0, false);
    frame();
    EXPECT_EQ(entity.get_component<TransformComponent>(), TransformComponent{});
    EXPECT_FALSE(doc.scene_dirty());
    ASSERT_TRUE(doc.redo());
    EXPECT_EQ(entity.get_component<TransformComponent>(), moved);
}

TEST_F(EditorPanels, MovingFocusWithinOneComponentAndUnloadingItsDrawerFinishSeparateEdits) {
    struct Pair { std::string first_, second_; };
    context_.schema().component<Pair>("test.pair", "pair")
        .property("first", &Pair::first_).property("second", &Pair::second_);
    const auto entity = context_.scene().create_entity();
    context_.select(entity);
    entity.add_component<Pair>();
    ImGuiID first{}, second{};
    registry_.add_plugin<TestDrawers>([&](editor::PluginRegistration& r) {
        r.property_drawer<Pair>("first", [&](const editor::PropertyField& field) {
            const bool changed = field.draw_default();
            first = ImGui::GetItemID();
            return changed;
        });
        r.property_drawer<Pair>("second", [&](const editor::PropertyField& field) {
            const bool changed = field.draw_default();
            second = ImGui::GetItemID();
            return changed;
        });
    });
    frame();
    auto& doc = context_.document();
    for (auto id: { first, second }) {
        ASSERT_NE(id, 0u);
        ImGui::ActivateItemByID(id);
        frame();
        ImGui::GetIO().AddInputCharactersUTF8("edited");
        frame();
        EXPECT_TRUE(doc.interacting());
    }
    ASSERT_TRUE(registry_.remove_plugin(editor::ComponentDrawers::id)); // Draws other fields, not this pair.
    EXPECT_TRUE(doc.interacting());
    ASSERT_TRUE(registry_.remove_plugin(TestDrawers::id));
    EXPECT_FALSE(doc.interacting());
    ASSERT_TRUE(doc.undo());
    EXPECT_EQ(entity.get_component<Pair>().first_, "edited");
    EXPECT_TRUE(entity.get_component<Pair>().second_.empty());
    ASSERT_TRUE(doc.undo());
    EXPECT_TRUE(entity.get_component<Pair>().first_.empty());
}

TEST_F(EditorPanels, InspectorNameCommitsOneEntryOrCancelsOnEscape) {
    using namespace vulcal::scene;
    auto& doc = context_.document();
    auto entity = context_.scene().create_entity();
    context_.select(entity);
    frame();
    frame();
    const auto start = ImGui::FindWindowByName("###window.inspector")->DC.CursorStartPos;
    auto& io = ImGui::GetIO();
    for (const auto key: { ImGuiKey_Escape, ImGuiKey_Enter }) {
        click({ start.x + 45, start.y + ImGui::GetFrameHeight() * 0.5f });
        for (const char* text: { "abc", "def" }) {
            io.AddInputCharactersUTF8(text);
            frame();
            EXPECT_TRUE(doc.interacting());
        }
        io.AddKeyEvent(key, true);
        frame();
        io.AddKeyEvent(key, false);
        frame();
        EXPECT_FALSE(doc.interacting());
        if (key == ImGuiKey_Escape) {
            EXPECT_FALSE(doc.can_undo());
            EXPECT_EQ(entity.get_component<TagComponent>().name_, "Entity");
        }
    }
    EXPECT_EQ(doc.undo_label(), "Rename Entity");
    ASSERT_TRUE(doc.undo());
    EXPECT_FALSE(doc.can_undo());
    EXPECT_EQ(entity.get_component<TagComponent>().name_, "Entity");
}

TEST_F(EditorPanels, InspectorPreventsSingularScaleFromNumericInput) {
    auto entity = context_.document().create_entity();
    frame();
    frame();
    auto& io = ImGui::GetIO();
    io.AddKeyEvent(ImGuiMod_Ctrl, true);
    click(inspector_row(4));
    io.AddKeyEvent(ImGuiKey_A, true);
    frame();
    io.AddKeyEvent(ImGuiKey_A, false);
    io.AddKeyEvent(ImGuiMod_Ctrl, false);
    io.AddInputCharactersUTF8("0");
    frame();
    io.AddKeyEvent(ImGuiKey_Enter, true);
    frame();
    const auto scale = entity.get_component<vulcal::scene::TransformComponent>().scale_;
    EXPECT_NEAR(scale.x, 0.0001f, 1e-6f);
    EXPECT_FLOAT_EQ(scale.y, 1.0f);
    EXPECT_FLOAT_EQ(scale.z, 1.0f);
}

TEST_F(EditorPanels, InspectorAddsAndRemovesOptionalComponentThroughMenus) {
    auto entity = context_.document().create_entity();
    frame();
    frame();
    open_add_component();
    choose_popup_action();
    ASSERT_TRUE(entity.has_component<vulcal::scene::MeshRendererComponent>());
    auto* window = ImGui::FindWindowByName("###window.inspector");
    const auto start = window->DC.CursorStartPos;
    const float y = start.y + ImGui::GetFrameHeightWithSpacing() * 5.0f + ImGui::GetTextLineHeightWithSpacing();
    click({ start.x + 40.0f, y + ImGui::GetFrameHeight() * 0.5f }, ImGuiMouseButton_Right);
    choose_popup_action();
    EXPECT_FALSE(entity.has_component<vulcal::scene::MeshRendererComponent>());
    EXPECT_TRUE(entity.has_component<vulcal::scene::TransformComponent>());
}

TEST_F(EditorPanels, ComponentOptionsButtonOpensTheRemovalMenu) {
    using namespace vulcal::scene;
    auto entity = context_.document().create_entity();
    entity.add_component<CameraComponent>();
    frame();
    frame();
    const auto* window = ImGui::FindWindowByName("###window.inspector");
    auto button = inspector_row(5);
    button.x = window->WorkRect.Max.x - 0.5f * ImGui::GetFrameHeight();
    click(button);
    choose_popup_action();
    EXPECT_FALSE(entity.has_component<CameraComponent>());
}

TEST_F(EditorPanels, InspectorAddsScriptComponentThroughMenu) {
    auto entity = context_.document().create_entity();
    frame();
    frame();
    open_add_component();
    choose_popup_action(4);
    EXPECT_TRUE(entity.has_component<vulcal::scene::ScriptComponent>());
}

TEST_F(EditorPanels, RegisteredComponentUsesDefaultWidgetsAndMenuWithoutACustomDrawer) {
    using namespace vulcal::reflect;
    enum class Mode { Idle = -7, Moving = 33 };
    struct Movement {
        bool hidden_ = false;
        bool enabled_ = false;
        bool locked_ = true;
        float speed_ = 1.0f;
        Mode mode_ = Mode::Idle;
    };
    auto& schema = context_.schema();
    schema.registry().type<Mode>("test.mode").value("idle", Mode::Idle).value("moving", Mode::Moving);
    schema.component<Movement>("test.movement", "movement")
            .display_name("Movement")
            .property("hidden", &Movement::hidden_, Hidden{})
            .property("enabled", &Movement::enabled_)
            .property("locked", &Movement::locked_, ReadOnly{}, Transient{})
            .property("speed", &Movement::speed_, Range{ 0, 12 }, Step{ 0.25 })
            .property("mode", &Movement::mode_);
    const auto entity = context_.document().create_entity();
    frame();
    frame();
    open_add_component();
    choose_popup_action(6);
    ASSERT_TRUE(entity.has_component<Movement>());
    const auto& component = entity.get_component<Movement>();
    const auto revision = context_.document().scene_revision();
    click(inspector_row(6));
    EXPECT_TRUE(component.enabled_);
    EXPECT_FALSE(component.hidden_);
    click(inspector_row(7));
    EXPECT_TRUE(component.locked_);
    EXPECT_EQ(context_.document().scene_revision(), revision + 1);
    enter_number(inspector_row(8), "150");
    EXPECT_FLOAT_EQ(component.speed_, 12.0f);
    click(inspector_row(9));
    choose_popup_action(1);
    EXPECT_EQ(component.mode_, Mode::Moving);
    click(inspector_row(5), ImGuiMouseButton_Right);
    choose_popup_action();
    EXPECT_FALSE(entity.has_component<Movement>());
}

TEST_F(EditorPanels, IntegerWidgetsPreserveValuesBeyondDoublePrecision) {
    struct Counters {
        std::int64_t delta_ = 0;
        std::uint64_t ticks_ = 0;
    };
    context_.schema().component<Counters>("test.counters", "counters")
            .property("delta", &Counters::delta_)
            .property("ticks", &Counters::ticks_);
    const auto entity = context_.document().create_entity();
    const auto& counters = entity.add_component<Counters>();
    frame();
    frame();
    enter_number(inspector_row(6), "-9007199254740993");
    enter_number(inspector_row(7), "9223372036854775809");
    EXPECT_EQ(counters.delta_, -9007199254740993LL);
    EXPECT_EQ(counters.ticks_, 9223372036854775809ULL);
}

TEST_F(EditorPanels, DrawerOverridesAreScopedAndCanDelegateToDefaultWidgets) {
    using namespace vulcal::reflect;
    struct Custom {
        float speed_ = 3.0f;
        bool enabled_ = false;
    };
    context_.schema().component<Custom>("test.custom", "custom")
            .property("speed", &Custom::speed_, DisplayName{ "Rate" }, Step{ 0.25 })
            .property("enabled", &Custom::enabled_);
    const auto entity = context_.document().create_entity();
    auto& custom = entity.add_component<Custom>();
    int calls = 0;
    registry_.add_plugin<TestDrawers>([&](editor::PluginRegistration& r) {
        r.object_drawer<Custom>([](editor::UILayout& ui, ValueRef object) { ui.default_properties(object); });
        r.property_drawer<Custom>("speed", [&](const editor::PropertyField& field) {
            ++calls;
            EXPECT_EQ(field.label_, "Rate");
            EXPECT_FLOAT_EQ(field.step(), 0.25f);
            if (!ImGui::Button("Reset")) return false;
            field.value_.set(0.0f);
            return true;
        });
    });
    const auto revision = context_.document().scene_revision();
    frame();
    frame();
    EXPECT_EQ(calls, 2);
    EXPECT_EQ(context_.document().scene_revision(), revision);
    click(inspector_row(6));
    EXPECT_FLOAT_EQ(custom.speed_, 0.0f);
    click(inspector_row(7));
    EXPECT_TRUE(custom.enabled_);
    EXPECT_EQ(context_.document().scene_revision(), revision + 2);
}

TEST_F(EditorPanels, TransformRotationStoresRadiansAndCameraBoundsFollowTheOtherPlane) {
    using namespace vulcal::scene;
    const auto entity = context_.document().create_entity();
    auto& camera = entity.add_component<CameraComponent>();
    camera.perspective_far_ = 3.0f;
    frame();
    frame();
    enter_number(inspector_row(3), "90");
    EXPECT_NEAR(entity.get_component<TransformComponent>().rotation_.x, glm::radians(90.0f), 1e-5f);
    auto near_row = inspector_row(9);
    near_row.y += ImGui::GetTextLineHeightWithSpacing(); // Aspect hint.
    enter_number(near_row, "100");
    EXPECT_NEAR(camera.perspective_near_, 2.99f, 1e-5f);
    EXPECT_FLOAT_EQ(camera.perspective_far_, 3.0f);
}

TEST_F(EditorPanels, InspectorRendersOpaqueColorSwatchesOnFirstSelectionAndInPlayMode) {
    const auto entity = context_.document().create_entity();
    const glm::vec3 color{ 0.17f, 0.72f, 0.41f };
    entity.add_component<vulcal::scene::LightComponent>().color_ = color;
    const auto swatch = ImGui::ColorConvertFloat4ToU32({ color.r, color.g, color.b, 1.0f });
    auto check = [&] {
        frame();
        const auto& vertices = ImGui::FindWindowByName("###window.inspector")->DrawList->VtxBuffer;
        EXPECT_TRUE(std::ranges::any_of(vertices, [&](const ImDrawVert& vertex) { return vertex.col == swatch; }));
    };
    check();
    context_.begin_play();
    check();
    context_.end_play();
}

TEST_F(EditorPanels, ColorPickerDragThroughCustomDrawerIsOneUndoStep) {
    using namespace vulcal::scene;
    auto& doc = context_.document();
    const auto entity = context_.scene().create_entity();
    context_.select(entity);
    const auto initial = entity.add_component<LightComponent>();
    ImVec2 swatch;
    registry_.add_plugin<TestDrawers>([&](editor::PluginRegistration& r) {
        r.property_drawer<LightComponent>("color", [&](const editor::PropertyField& field) {
            const bool changed = field.draw_default();
            const auto max = ImGui::GetItemRectMax();
            swatch = { max.x - ImGui::GetFrameHeight() / 2, max.y - ImGui::GetFrameHeight() / 2 };
            return changed;
        });
    });
    frame();
    frame();
    click(swatch);
    frame();
    ASSERT_EQ(ImGui::GetCurrentContext()->OpenPopupStack.Size, 1);
    const auto* picker = ImGui::GetCurrentContext()->OpenPopupStack[0].Window;
    ASSERT_NE(picker, nullptr);
    const auto start = picker->DC.CursorStartPos;
    auto& io = ImGui::GetIO();
    io.AddMousePosEvent(start.x + 45, start.y + 55);
    frame();
    io.AddMouseButtonEvent(0, true);
    frame();
    for (int i = 1; i <= 4; ++i) {
        io.AddMousePosEvent(start.x + 45 + i * 10, start.y + 55);
        frame();
    }
    io.AddMouseButtonEvent(0, false);
    frame();
    EXPECT_NE(entity.get_component<LightComponent>(), initial);
    EXPECT_EQ(doc.undo_label(), "Edit Light");
    ASSERT_TRUE(doc.undo());
    EXPECT_EQ(entity.get_component<LightComponent>(), initial);
    EXPECT_FALSE(doc.can_undo());
}

TEST_F(EditorPanels, ConditionalLightFieldsAndPlayModeUseTheCurrentInstance) {
    using namespace vulcal::scene;
    const auto entity = context_.document().create_entity();
    auto& light = entity.add_component<LightComponent>();
    bool range = false;
    bool shadows = false;
    bool read_only = false;
    registry_.add_plugin<TestDrawers>([&](editor::PluginRegistration& r) {
        r.property_drawer<LightComponent>("range", [&](const editor::PropertyField& field) {
            range = true;
            read_only = field.value_.read_only();
            return field.draw_default();
        });
        r.property_drawer<LightComponent>("shadow_enabled", [&](const editor::PropertyField& field) {
            shadows = true;
            return field.draw_default();
        });
    });
    frame();
    EXPECT_TRUE(shadows);
    EXPECT_FALSE(range);
    shadows = false;
    light.type_ = LightType::Point;
    frame();
    EXPECT_FALSE(shadows);
    EXPECT_TRUE(range);
    EXPECT_FALSE(read_only);
    context_.begin_play();
    frame();
    EXPECT_TRUE(read_only);
    context_.end_play();
    frame();
    EXPECT_FALSE(read_only);
}

TEST_F(EditorPanels, InspectorAllowsMultipleSceneLights) {
    context_.scene().create_entity("Sun").add_component<vulcal::scene::LightComponent>();
    auto entity = context_.document().create_entity();
    frame();
    frame();
    open_add_component();
    choose_popup_action(2);
    EXPECT_TRUE(entity.has_component<vulcal::scene::LightComponent>());
}

TEST_F(EditorPanels, PlayingHierarchyAllowsSelectionButDisablesCreateAndDelete) {
    context_.document().create_entity();
    context_.begin_play();
    context_.select({});
    frame();
    frame();
    click(first_row());
    ASSERT_TRUE(context_.selected_entity());
    const auto selected = context_.selected_entity();
    click(first_row(), ImGuiMouseButton_Right);
    choose_popup_action();
    EXPECT_TRUE(context_.scene().contains(selected));
    EXPECT_EQ(context_.selected_entity(), selected);
    // Close the disabled menu and try the blank-window Create command.
    click({ 100.0f, 400.0f });
    click({ 100.0f, 300.0f }, ImGuiMouseButton_Right);
    choose_popup_action();
    EXPECT_EQ(context_.scene().registry().view<vulcal::scene::TagComponent>().size(), 1u);
}

TEST_F(EditorPanels, PlayingInspectorDisablesNameAndAddComponent) {
    context_.document().create_entity();
    context_.begin_play();
    const auto runtime = context_.selected_entity();
    frame();
    frame();
    const auto* window = ImGui::FindWindowByName("###window.inspector");
    click({ window->DC.CursorStartPos.x + 40.0f, window->DC.CursorStartPos.y + ImGui::GetFrameHeight() * 0.5f });
    ImGui::GetIO().AddInputCharactersUTF8("Unexpected edit");
    frame();
    EXPECT_EQ(runtime.get_component<vulcal::scene::TagComponent>().name_, "Entity");
    EXPECT_FALSE(ImGui::GetIO().WantTextInput);
    open_add_component();
    EXPECT_EQ(ImGui::GetCurrentContext()->OpenPopupStack.Size, 0);
    EXPECT_FALSE(runtime.has_component<vulcal::scene::ScriptComponent>());
}

TEST_F(EditorPanels, PlayingInspectorDisablesTransformAndComponentRemoval) {
    auto edit = context_.document().create_entity();
    edit.add_component<vulcal::scene::ScriptComponent>().script_path_ = "assets/test.lua";
    context_.begin_play();
    const auto runtime = context_.selected_entity();
    frame();
    frame();
    const auto* window = ImGui::FindWindowByName("###window.inspector");
    const auto start = window->DC.CursorStartPos;
    auto& io = ImGui::GetIO();
    io.AddKeyEvent(ImGuiMod_Ctrl, true);
    click(inspector_row(4));
    io.AddInputCharactersUTF8("25");
    io.AddKeyEvent(ImGuiMod_Ctrl, false);
    io.AddKeyEvent(ImGuiKey_Enter, true);
    frame();
    io.AddKeyEvent(ImGuiKey_Enter, false);
    frame();
    EXPECT_FLOAT_EQ(runtime.get_component<vulcal::scene::TransformComponent>().scale_.x, 1.0f);
    // The Script header follows Transform's three rows.
    const float header_y = start.y + ImGui::GetFrameHeightWithSpacing() * 5.0f + ImGui::GetTextLineHeightWithSpacing();
    click({ start.x + 40.0f, header_y + ImGui::GetFrameHeight() * 0.5f }, ImGuiMouseButton_Right);
    if (ImGui::GetCurrentContext()->OpenPopupStack.Size != 0) choose_popup_action();
    EXPECT_TRUE(runtime.has_component<vulcal::scene::ScriptComponent>());
    EXPECT_EQ(runtime.get_component<vulcal::scene::ScriptComponent>().script_path_, "assets/test.lua");
}

struct Preferences {
    bool grid_ = false;
    bool snap_ = false;
};

struct ConflictingDrawers {
    static constexpr auto id = "conflict";
    bool object_;
    void register_editor(editor::PluginRegistration& r) {
        r.add_operator({ "conflict.partial", "Partial", {}, [](const auto&) { return editor::OperatorResult::Finished; } });
        if (object_) r.object_drawer<Preferences>([](auto&, auto) {});
        else r.property_drawer<Preferences>("grid", [](const auto&) { return false; });
    }
};

TEST_F(EditorPanels, OrdinaryObjectsUsePluginDrawersWithAtomicRegistrationAndDefaultFallback) {
    vulcal::reflect::Registry types;
    types.type<Preferences>("prefs").property("grid", &Preferences::grid_).property("snap", &Preferences::snap_);
    Preferences prefs;
    int calls = 0;
    registry_.add_plugin<TestDrawers>([&](editor::PluginRegistration& r) {
        r.object_drawer<Preferences>([](editor::UILayout& ui, auto object) {
            ui.row([&](editor::UILayout& row) { row.default_properties(object); });
        });
        r.property_drawer<Preferences>("grid", [&](const editor::PropertyField& field) {
            ++calls;
            EXPECT_THROW(registry_.remove_plugin(TestDrawers::id), std::logic_error);
            return field.draw_default();
        });
    });
    for (bool object: { true, false }) {
        EXPECT_THROW(registry_.add_plugin<ConflictingDrawers>(object), std::invalid_argument);
        EXPECT_FALSE(registry_.find("conflict.partial"));
    }
    auto draw = [&] {
        ImGui::NewFrame();
        ImGui::SetNextWindowSize({ 600, 400 });
        ImGui::Begin("Preferences");
        editor::UILayout ui(types, &registry_);
        ui.properties(prefs);
        ImGui::End();
        ImGui::Render();
        return ui.edit_state();
    };
    EXPECT_FALSE(draw().changed_);
    EXPECT_EQ(calls, 1);
    ASSERT_TRUE(registry_.remove_plugin(TestDrawers::id));
    EXPECT_FALSE(draw().changed_);
    EXPECT_EQ(calls, 1);
    const auto start = ImGui::FindWindowByName("Preferences")->DC.CursorStartPos;
    auto& io = ImGui::GetIO();
    io.AddMousePosEvent(start.x + ImGui::GetFontSize() * 10 + 5, start.y + 6);
    draw();
    io.AddMouseButtonEvent(0, true);
    EXPECT_TRUE(draw().began_);
    EXPECT_FALSE(prefs.grid_);
    io.AddMouseButtonEvent(0, false);
    const auto edit = draw();
    EXPECT_TRUE(edit.changed_);
    EXPECT_TRUE(edit.ended_);
    EXPECT_TRUE(prefs.grid_);
    EXPECT_FALSE(prefs.snap_);
    EXPECT_FALSE(draw().changed_);
}

TEST_F(EditorPanels, EscapeRestoresTextAndEndsEditingEvenWithATrailingDrawerButton) {
    struct Settings { std::string name_ = "Before"; } settings;
    vulcal::reflect::Registry types;
    types.type<Settings>("settings").property("name", &Settings::name_);
    ImGuiID input = 0;
    registry_.add_plugin<TestDrawers>([&](editor::PluginRegistration& r) {
        r.property_drawer<Settings>("name", [&](const editor::PropertyField& field) {
            const bool changed = field.draw_default();
            input = ImGui::GetItemID();
            field.ui_.button(ICON_LC_ROTATE_CCW "  Reset");
            return changed;
        });
    });
    for (bool reflected: { false, true }) {
        SCOPED_TRACE(reflected);
        auto draw = [&] {
            ImGui::NewFrame();
            ImGui::SetNextWindowSize({ 500, 250 });
            ImGui::Begin("Preferences");
            editor::UILayout ui(types, &registry_);
            if (reflected) ui.properties(settings);
            else {
                ui.input_text("##name", settings.name_);
                input = ImGui::GetItemID();
            }
            ImGui::End();
            ImGui::Render();
            return ui.edit_state();
        };
        auto& io = ImGui::GetIO();
        EXPECT_FALSE(draw().changed_);
        ASSERT_NE(input, 0u);
        ImGui::ActivateItemByID(input);
        EXPECT_TRUE(draw().began_);
        io.AddInputCharactersUTF8("Edited");
        EXPECT_TRUE(draw().changed_);
        EXPECT_NE(settings.name_, "Before");
        io.AddKeyEvent(ImGuiKey_Escape, true);
        const auto cancelled = draw();
        EXPECT_EQ(settings.name_, "Before");
        EXPECT_TRUE(cancelled.changed_);
        EXPECT_TRUE(cancelled.cancelled_);
        EXPECT_TRUE(cancelled.ended_);
        io.AddKeyEvent(ImGuiKey_Escape, false);
        const auto idle = draw();
        EXPECT_FALSE(idle.began_ || idle.changed_ || idle.ended_ || idle.cancelled_);
    }
}

TEST_F(EditorPanels, NestedDisabledDrawersCannotModifyValuesAndExceptionsRestoreLayoutScopes) {
    vulcal::reflect::Registry types;
    types.type<Preferences>("prefs").property("grid", &Preferences::grid_);
    Preferences prefs;
    int calls = 0;
    registry_.add_plugin<TestDrawers>([&](editor::PluginRegistration& r) {
        r.property_drawer<Preferences>("grid", [&](const editor::PropertyField& field) {
            ++calls;
            EXPECT_TRUE(field.value_.read_only());
            EXPECT_THROW(field.value_.set(true), std::logic_error);
            if (calls == 1) throw std::runtime_error("Broken drawer");
            return true;
        });
    });
    ImGui::NewFrame();
    ImGui::SetNextWindowSize({ 500, 400 });
    ImGui::Begin("Preferences");
    editor::UILayout ui(types, &registry_);
    auto attempt = [&] {
        ui.enabled(false, [&](auto& disabled) {
            disabled.enabled(true, [&](auto& nested) {
                nested.group("details", [&](auto& group) { group.properties(prefs); });
            });
        });
    };
    EXPECT_THROW(attempt(), std::runtime_error);
    EXPECT_NO_THROW(attempt());
    EXPECT_EQ(calls, 2);
    EXPECT_FALSE(ui.changed());
    EXPECT_FALSE(prefs.grid_);
    EXPECT_TRUE(registry_.remove_plugin(TestDrawers::id));
    ui.custom([] { return ImGui::Button("OK"); });
    EXPECT_FALSE(ImGui::GetItemFlags() & ImGuiItemFlags_Disabled);
    ImGui::End();
    ImGui::Render();
}

TEST_F(EditorPanels, ActionInPropertyDrawerExecutesAfterDraftCommitAndOnlyOnce) {
    using namespace editor;
    context_.schema().component<Preferences>("prefs", "prefs").property("grid", &Preferences::grid_);
    const auto entity = context_.document().create_entity();
    entity.add_component<Preferences>();
    const auto revision = context_.document().scene_revision();
    ImVec2 button;
    int runs = 0;
    registry_.add_plugin<TestDrawers>([&](PluginRegistration& r) {
        r.add_operator({ "prefs.apply", "Apply", {}, [&](const EditorContext& ctx) {
            ++runs;
            EXPECT_EQ(entity, ctx.target_entity());
            EXPECT_TRUE(entity.get_component<Preferences>().grid_);
            EXPECT_EQ(ctx.document().scene_revision(), revision + 1);
            return OperatorResult::Finished;
        } });
        r.property_drawer<Preferences>("grid", [&](const PropertyField& field) {
            const bool clicked = field.ui_.action("prefs.apply");
            button = ImGui::GetItemRectMin();
            if (!clicked) return false;
            field.value_.set(true);
            return true;
        });
    });
    frame();
    frame();
    click({ button.x + 5, button.y + 5 });
    frame();
    EXPECT_EQ(runs, 1);
}

TEST_F(EditorPanels, NamedEntityPresetAndDefaultCreationUseOneUndoStepEach) {
    using namespace editor;
    using namespace vulcal::scene;
    auto& doc = context_.document();
    ASSERT_EQ(registry_.execute("entity.create", registry_.context(), CreateEntityParams{ "Point Light" }), OperatorResult::Finished);
    const auto target = context_.selected_entity();
    EXPECT_EQ(target.get_component<TagComponent>().name_, "Point Light");
    EXPECT_EQ(doc.undo_label(), "Create Entity");
    ASSERT_TRUE(doc.undo());
    EXPECT_TRUE(context_.scene().registry().view<IDComponent>().empty());
    ASSERT_TRUE(doc.redo());
    EXPECT_EQ(context_.selected_entity().get_component<TagComponent>().name_, "Point Light");
    ASSERT_EQ(registry_.invoke("entity.create", registry_.context()), OperatorResult::Finished);
    EXPECT_EQ(context_.selected_entity().get_component<TagComponent>().name_, "Entity");
}

TEST_F(EditorPanels, ReflectedDraftAndPresetButtonShareExecutionWithoutSharingParameters) {
    using namespace editor;
    struct Options { bool grid = false; };
    ImVec2 button;
    std::vector<bool> results;
    registry_.add_plugin<TestDrawers>([&](PluginRegistration& r) {
        r.parameter_types().type<Options>("Options").property("grid", &Options::grid);
        r.add_operator<Options>({ .id_ = "options.apply", .label_ = "Grid Settings",
            .execute_ = [&](const EditorContext&, const Options& p) {
                results.push_back(p.grid);
                return OperatorResult::Finished;
            }, .invoke_ = Invoke::PropertiesDialog });
        r.property_drawer<Options>("grid", [](const PropertyField& field) {
            field.value_.set(true);
            return true;
        });
        r.panel({ "options.preset", "hierarchy", Region::Header, [&](UILayout& ui, const EditorContext& ctx) {
            EXPECT_EQ(&ctx.operators(), &registry_);
            ui.action("options.apply", Options{ false });
            button = ImGui::GetItemRectMin();
        } });
    });
    frame();
    frame();
    click({ button.x + 4, button.y + 4 });
    ASSERT_EQ(results, (std::vector<bool>{ false }));
    ASSERT_EQ(registry_.invoke("options.apply", registry_.context()), OperatorResult::Pending);
    frame();
    frame();
    ASSERT_EQ(results.size(), 1u);
    auto* dialog = ImGui::FindWindowByName("Grid Settings");
    ASSERT_NE(dialog, nullptr);
    ImGui::ActivateItemByID(dialog->GetID("OK"));
    frame();
    EXPECT_EQ(results, (std::vector<bool>{ false, true }));
    EXPECT_TRUE(registry_.pending_operator().empty());
}

class CommandSearchUI : public EditorPanels {
protected:
    void SetUp() override {
        EditorPanels::SetUp();
        registry_.add_plugin<editor::CommandSearchPlugin>();
    }

    void key(ImGuiKey key) {
        ImGui::GetIO().AddKeyEvent(key, true);
        frame();
        ImGui::GetIO().AddKeyEvent(key, false);
        frame();
    }

    void open(const char* text) {
        ASSERT_EQ(registry_.invoke(editor::CommandSearchPlugin::command, registry_.context()), editor::OperatorResult::Pending);
        frame();
        frame();
        frame();
        ASSERT_TRUE(ImGui::GetIO().WantTextInput);
        ImGui::GetIO().AddInputCharactersUTF8(text);
        frame();
        frame();
    }
};

TEST_F(CommandSearchUI, KeyboardWrapsPastDisabledCommandsAndScrollsToTheSelection) {
    using namespace editor;
    int choice = -1;
    registry_.add_plugin<TestDrawers>([&](PluginRegistration& r) {
        for (int i = 0; i <= 15; ++i) {
            r.add_operator({ "pick." + std::to_string(i), "Choice " + std::to_string(100 + i),
                [i](const auto&) { return i != 1; },
                [&, i](const auto&) { choice = i; return OperatorResult::Finished; } });
        }
    });
    open("pick.");
    key(ImGuiKey_DownArrow);
    key(ImGuiKey_Enter);
    EXPECT_EQ(choice, 2);
    EXPECT_TRUE(registry_.pending_operator().empty());
    open("pick.");
    key(ImGuiKey_UpArrow);
    auto* popup = ImGui::FindWindowByName("Command Search");
    ASSERT_NE(popup, nullptr);
    ASSERT_EQ(popup->DC.ChildWindows.Size, 1);
    EXPECT_GT(popup->DC.ChildWindows[0]->Scroll.y, 0);
    key(ImGuiKey_Enter);
    EXPECT_EQ(choice, 15);
    EXPECT_FALSE(context_.document().can_undo());
}

TEST_F(CommandSearchUI, DisabledAndEmptyResultsIgnoreEnterAndEscapeLeavesNoHistory) {
    using namespace editor;
    open("entity.delete");
    key(ImGuiKey_Enter);
    EXPECT_EQ(registry_.pending_operator(), CommandSearchPlugin::command);
    key(ImGuiKey_Escape);
    EXPECT_TRUE(registry_.pending_operator().empty());
    open("unknown command");
    key(ImGuiKey_UpArrow);
    key(ImGuiKey_Enter);
    EXPECT_EQ(registry_.pending_operator(), CommandSearchPlugin::command);
    key(ImGuiKey_Escape);
    EXPECT_TRUE(ImGui::GetCurrentContext()->OpenPopupStack.empty());
    EXPECT_FALSE(context_.document().can_undo());
}

TEST_F(CommandSearchUI, MouseInvokesALateCommandWithoutStealingTheFrozenTarget) {
    using namespace editor;
    const auto target = context_.document().create_entity();
    auto other = context_.scene().create_entity();
    open("tools.late");
    context_.select(other);
    int runs = 0;
    registry_.add_plugin<TestDrawers>([&](PluginRegistration& r) {
        r.add_operator({ "tools.late", std::string(200, 'A'), {}, [&](const EditorContext& ctx) {
            EXPECT_EQ(ctx.target_entity(), target);
            ++runs;
            return OperatorResult::Finished;
        } });
    });
    frame();
    frame();
    auto* popup = ImGui::FindWindowByName("Command Search");
    ASSERT_NE(popup, nullptr);
    ASSERT_EQ(popup->DC.ChildWindows.Size, 1);
    auto* results = popup->DC.ChildWindows[0];
    EXPECT_EQ(results->ScrollMax.x, 0);
    click({ results->Pos.x + 25, results->Pos.y + 10 });
    EXPECT_EQ(runs, 1);
    EXPECT_TRUE(registry_.pending_operator().empty());
}

TEST_F(CommandSearchUI, ReplacementAndPollChangesCannotRedirectAnInFlightEnter) {
    using namespace editor;
    int runs = 0;
    bool enabled = true;
    const auto install = [&](PluginRegistration& r) {
        const auto run = [&](const EditorContext&) { ++runs; return OperatorResult::Finished; };
        r.add_operator({ "tools.one", "First", [&](const auto&) { return enabled; }, run });
        r.add_operator({ "tools.two", "Second", {}, run });
    };
    registry_.add_plugin<TestDrawers>(install);
    open("tools.");
    ASSERT_TRUE(registry_.remove_plugin(TestDrawers::id));
    registry_.add_plugin<TestDrawers>(install);
    key(ImGuiKey_Enter);
    EXPECT_EQ(runs, 0);
    EXPECT_EQ(registry_.pending_operator(), CommandSearchPlugin::command);
    enabled = false;
    key(ImGuiKey_Enter);
    EXPECT_EQ(runs, 0);
    ASSERT_TRUE(registry_.remove_plugin(TestDrawers::id));
    key(ImGuiKey_Enter);
    EXPECT_EQ(runs, 0);
    EXPECT_EQ(registry_.pending_operator(), CommandSearchPlugin::command);
}

TEST_F(CommandSearchUI, DocumentChangesPlayAndPluginUnloadCloseThePopup) {
    using namespace editor;
    auto check_closed = [&] {
        frame();
        EXPECT_TRUE(registry_.pending_operator().empty());
        EXPECT_TRUE(ImGui::GetCurrentContext()->OpenPopupStack.empty());
    };
    open("create");
    context_.document().new_scene();
    check_closed();
    open("create");
    context_.begin_play();
    check_closed();
    context_.end_play();
    open("create");
    ASSERT_TRUE(registry_.remove_plugin(CommandSearchPlugin::id));
    check_closed();
    EXPECT_EQ(registry_.shortcut(CommandSearchPlugin::command), ImGuiKey_None);
    EXPECT_FALSE(registry_.find(CommandSearchPlugin::command));
}

TEST_F(CommandSearchUI, AFailingChoiceReplacesSearchWithTheStandardErrorDialog) {
    using namespace editor;
    registry_.add_plugin<TestDrawers>([](PluginRegistration& r) {
        r.add_operator({ "tools.fail", "Fail", {}, [](const EditorContext&) -> OperatorResult {
            throw std::runtime_error("operation failed");
        } });
    });
    open("tools.fail");
    key(ImGuiKey_Enter);
    EXPECT_TRUE(registry_.pending_operator().empty());
    ASSERT_EQ(ImGui::GetCurrentContext()->OpenPopupStack.Size, 1);
    EXPECT_EQ(ImGui::GetCurrentContext()->OpenPopupStack[0].Window, ImGui::FindWindowByName("Operation Failed"));
}

TEST_F(EditorPanels, ActionMenuClosesBeforeInvokingTheChoiceAndPreservesItsTarget) {
    using namespace editor;
    auto target = context_.document().create_entity();
    auto other = context_.document().create_entity();
    bool prepared = false;
    ImVec2 button;
    registry_.add_plugin<TestDrawers>([&](PluginRegistration& r) {
        r.add_operator({ .id_ = "tools.pick", .label_ = "Choose", .invoke_ = Invoke::ActionMenu,
            .draw_ = [&](UILayout& ui, const EditorContext&) {
                ui.action("tools.confirm");
                button = ImGui::GetItemRectMin();
            } });
        r.add_operator({ .id_ = "tools.confirm", .label_ = "Confirm",
            .execute_ = [](const EditorContext&) { ADD_FAILURE(); return OperatorResult::Finished; },
            .invoke_ = Invoke::Confirm, .prepare_ = [&](const EditorContext& ctx) {
                EXPECT_TRUE(registry_.pending_operator().empty());
                EXPECT_TRUE(ImGui::GetCurrentContext()->BeginPopupStack.empty());
                EXPECT_EQ(ctx.target_entity(), target);
                prepared = true;
                return true;
            } });
    });
    EXPECT_EQ(registry_.execute("tools.pick", registry_.context()), OperatorResult::Disabled);
    ASSERT_EQ(registry_.invoke("tools.pick", registry_.context(target)), OperatorResult::Pending);
    context_.select(other);
    frame();
    frame();
    click({ button.x + 4, button.y + 4 });
    EXPECT_TRUE(prepared);
    EXPECT_EQ(registry_.pending_operator(), "tools.confirm");
    frame();
    EXPECT_EQ(ImGui::GetCurrentContext()->OpenPopupStack.Size, 1);
}

TEST_F(EditorPanels, ConfirmationClosesOnEscapeOrOwnerUnloadWithoutExecuting) {
    using namespace editor;
    registry_.add_plugin<TestDrawers>([&](PluginRegistration& r) {
        r.add_operator({ .id_ = "tools.confirm", .label_ = "Confirm Action",
            .execute_ = [](const EditorContext&) { ADD_FAILURE(); return OperatorResult::Finished; },
            .description_ = "Apply this operation?", .invoke_ = Invoke::Confirm });
    });
    auto open = [&] {
        ASSERT_EQ(registry_.invoke("tools.confirm", registry_.context()), OperatorResult::Pending);
        frame();
        frame();
        EXPECT_EQ(ImGui::GetCurrentContext()->OpenPopupStack.Size, 1);
    };
    open();
    ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, true);
    frame();
    ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, false);
    frame();
    EXPECT_TRUE(registry_.pending_operator().empty());
    open();
    ASSERT_TRUE(registry_.remove_plugin(TestDrawers::id));
    frame();
    EXPECT_EQ(ImGui::GetCurrentContext()->OpenPopupStack.Size, 0);
}

} // namespace
