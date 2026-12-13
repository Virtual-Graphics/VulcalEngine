# Vulcal Editor 开发与 Review 指南

`apps/vulcal_editor/main.cpp` 负责创建应用和挂载 `EditorLayer`。`vulcal_editor_state` 提供编辑会话和场景文档，可在不创建窗口的情况下测试。`vulcal_editor_lib` 在其上接入 ImGui、面板和插件。独立播放器继续直接使用引擎。

## 从复制实体看一次完整操作

1. [EntityPlugin](plugins/entity_plugin.cpp) 注册 `entity.duplicate`，将它接到 `hierarchy.entity` 右键菜单和 `Ctrl+D`。
2. [HierarchyPlugin](panels/hierarchy_panel.cpp) 将右键行对应的实体传给 [EditorContext](core/editor_context.h)。快捷键不传显式目标，使用当前选择。右键打开菜单本身不改变选择。
3. [菜单和快捷键](ui/operator_ui.cpp) 查询同一份注册数据。相机捕获、文本输入、活动控件和弹窗会阻止全局快捷键。菜单使用 Operator ID 建立 ImGui 控件 ID，显示名可以独立修改。
4. [Workspace](workspace/workspace.cpp) 在 Hierarchy 窗口绘制结束后执行操作。[EditorRegistry](core/editor_registry.cpp) 在执行前再次检查 `poll`。Play 期间、目标失效或存在 Environment 组件时禁止复制。显式目标失效时不会退回到选中项。
5. [SceneDocument](services/scene_document.cpp) 使用会话的 Schema 复制实体，成功后增加修订号并选中副本。失败时原选择和修订号保持不变。

## 新增一个静态插件

下面的插件向 Scene 菜单和快捷键表添加清除选择操作。插件只依赖公开的注册接口。

```cpp
#include "vulcal_editor/core/editor_context.h"
#include "vulcal_editor/core/editor_registry.h"

struct SelectionTools {
    static constexpr auto id = "tools.selection";

    void register_editor(editor::PluginRegistration& r) {
        r.add_operator({
            .id_ = "tools.clear_selection",
            .label_ = "Clear Selection",
            .poll_ = [](const editor::EditorContext& ctx) {
                return static_cast<bool>(ctx.session().selected_entity());
            },
            .execute_ = [](const editor::EditorContext& ctx) {
                ctx.session().select({});
                return editor::OperatorResult::Finished;
            },
        });
        r.menu("Scene", "tools.clear_selection", true);
        r.bind(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_A, "tools.clear_selection");
    }
};
```

在应用入口保留 `EditorLayer` 引用。下例中的 `app` 是已有的 `engine::Application`。将插件定义放在 `main()` 之前，用以下代码替换原有的 `push_layer` 调用。

```cpp
auto layer = std::make_unique<editor::EditorLayer>();
auto& editor_layer = *layer;
app.push_layer(std::move(layer));
editor_layer.registry().add_plugin<SelectionTools>();
```

`push_layer` 同步调用 `on_attach()` 并安装内置插件。引用已注册操作的扩展应在对应提供者之后注册。`menu` 和 `popup` 的第三个参数控制是否在项目前插入分隔线。现有主菜单为 `File`、`Scene` 和 `View`。传入新名称会创建主菜单。Hierarchy 已提供 `hierarchy.entity` 和 `hierarchy.blank` 两个弹出菜单。

### 注册和调用约定

- `EditorRegistry` 绑定一个 `EditorSession`。插件 ID 和操作 ID 分别唯一。同一菜单内不允许重复引用同一操作，全局按键组合也必须唯一。发生冲突或注册函数抛出异常时，注册表不会留下部分条目。
- 插件实例地址稳定，回调可以捕获 `this`。通过构造参数借用的服务需要比插件活得更久。临时 `PluginRegistration` 只在注册期间有效。注册表回滚覆盖注册项，插件持有的资源由插件析构负责。
- `poll_` 和 `checked_` 应当只查询状态。操作返回 `Finished`、`Cancelled` 或 `Disabled`。调用未知 ID 会抛出异常。编辑器通过 `EditorActions::run_guarded()` 将执行异常交给错误对话框。绘制菜单时遇到状态查询异常会禁用相应条目，悬停可查看错误。
- 在回调之外调用 `remove_plugin(id)`。仍被其他插件引用时，先移除依赖方。编辑器关闭时按注册逆序清理。注册表变更后应重新查询 `find()`、`find_window()` 的结果和菜单、按键、窗口、面板、工具栏视图。
- `EditorContext` 只在本次调用期间借用。需要跨帧跟踪实体的工具应在当前场景中重新解析 UUID。场景切换、进入和退出 Play 都可能改变实体所在的场景。

## 注册窗口、面板与工具栏

窗口是可停靠的容器，面板负责绘制窗口内的一段内容。下例添加一个默认关闭的 Scene Tools 窗口，在工具栏右侧放置开关，并在 Inspector 的组件列表与 Add Component 之间插入一个折叠区。无须修改 `EditorLayer` 或手写 ImGui 窗口。

```cpp
#include "vulcal_editor/core/editor_context.h"
#include "vulcal_editor/core/editor_registry.h"
#include "vulcal_editor/ui/ui_layout.h"
#include <IconsLucide.h>

struct SceneTools {
    static constexpr auto id = "tools.scene";

    void register_editor(editor::PluginRegistration& r) {
        using namespace editor;
        r.window({ .id_ = "scene_tools", .title_ = "Scene Tools", .dock_ = DockArea::Left,
                   .icon_ = ICON_LC_BOXES, .default_open_ = false });
        r.panel({ "scene_tools.main", "scene_tools", Region::Content,
            [](UILayout& ui, const EditorContext&) { ui.action("entity.create"); } });
        r.panel({ .id_ = "scene_tools.selection", .window_ = "inspector",
            .draw_ = [](UILayout& ui, const EditorContext&) { ui.action("entity.duplicate"); },
            .title_ = "Selection tools",
            .poll_ = [](const EditorContext& ctx) { return static_cast<bool>(ctx.target_entity()); } });
        r.toolbar("view.scene_tools", ToolbarGroup::Right);
    }
};
```

在 `push_layer` 之后调用 `editor_layer.registry().add_plugin<SceneTools>();`。打开 **View → Scene Tools**，即可在左侧标签页创建实体。选中实体后，Inspector 才会显示 Selection tools。通过 `editor_layer.registry().remove_plugin(SceneTools::id);` 可同时移除窗口、面板、菜单项和按钮。

- **窗口**：`r.window` 自动注册 `view.<窗口 ID>` 操作和 View 菜单项。窗口和面板 ID 各自全局唯一，仅使用英文字母、数字、`.`、`_` 和 `-`。更改标题或图标时保持 ID 不变，以保留停靠位置。`DockArea` 支持 `Left`、`Center`、`Right` 和 `Floating`（默认）。
- **区域**：按 `Header` → `Content`（默认）→ `Footer` 绘制，同一区域按注册顺序排列。`poll_` 为假时隐藏面板，`title_` 非空时生成折叠区。Play 期间 [Inspector](panels/inspector_panel.cpp) 的扩展控件与内置控件一起禁用。像 [Viewport](panels/viewport_panel.cpp) 这样的 `canvas_` 窗口可扩展 Header，但最多有一个 Content，不能添加 Footer。
- **工具栏**：`r.toolbar` 复用已有 Operator 的图标、可用性和执行逻辑，每个操作只能绑定一次。可指定 `ToolbarGroup`（左、中、右）和 `ToolbarStyle`（`Icon`、`Label`、`Positive`、`Destructive`）。宽度不足时先收起文字，再将按钮移入 `…` 菜单。
- **布局**：`registry.workspace()` 提供 `is_open`、`set_open` 和 `reset_layout`。窗口显隐与 ImGui 停靠位置一同写入 `vulcal_editor.ini`。窄窗口临时使用标签页，不覆盖常规停靠布局。**View → Reset Layout** 恢复各窗口的默认显隐与停靠区域。

## 用 UILayout 绘制属性和表单

[UILayout](ui/ui_layout.h) 在当前 ImGui 窗口中即时绘制。每帧为每个编辑目标新建一个布局。普通对象只需要反射注册表，不必成为 ECS 组件，也不必创建 `EditorSession`。下面的 `register_preferences` 在初始化时调用一次，`draw_preferences` 在窗口绘制时调用。

```cpp
#include "vulcal_editor/ui/ui_layout.h"

struct Preferences {
    bool show_grid_ = true;
    float spacing_ = 1.0f;
};

void register_preferences(vulcal::reflect::Registry& types) {
    using namespace vulcal::reflect;
    types.type<Preferences>("tools.preferences")
        .property("show_grid", &Preferences::show_grid_)
        .property("spacing", &Preferences::spacing_, Range{ 0.1, 10 }, Step{ 0.1 });
}

bool draw_preferences(const vulcal::reflect::Registry& types, Preferences& prefs) {
    editor::UILayout ui(types);
    ui.properties(prefs);
    return ui.changed();
}
```

按需求选择最小的自定义范围：

1. 默认用 `ui.properties(object)` 按注册顺序绘制。优先用 `DisplayName`、`Range`、`Step`、`Color`、`Hidden` 和 `ReadOnly` 配置字段。
2. 要改变顺序或做条件布局，用 `ui.prop(prefs, "show_grid")` 和 `ui.enabled(prefs.show_grid_, [&](auto& body) { body.prop(prefs, "spacing"); })`。`row` 默认分两列，`column` 把多个控件放进一列，`group` 还提供稳定 ID。绘制多个同类型对象时，用不同的组 ID 隔离控件状态。
3. 需要在多个窗口复用时，用 `PluginRegistration::object_drawer<T>` 注册对象布局，或用 `property_drawer<T>` 替换单个字段。传入 `UILayout ui(types, &registry)` 启用这些插件。每种对象和每个“类型 + 字段名”只能注册一个对应的 Drawer。卸载插件后自动恢复默认绘制。见[计时器示例](../vulcal_engine/reflection/README.md#局部自定义绘制)和[内置组件](plugins/component_drawers.cpp)。
4. 只有通用控件不足时才用 `ui.custom(...)` 绘制原生 ImGui，回调返回是否实际写入。插件负责配平自己打开的 ImGui 栈。`UILayout`、`PropertyField` 和借用的 `ValueRef` 都不应跨帧保存。

不涉及反射的表单直接用 `editor::UILayout ui;`。[New Project](dialogs/new_project_dialog.cpp) 和 [Build Settings](dialogs/build_settings_dialog.cpp) 自行持有草稿，复用 `input_text`、`value_with_tools`、`primary_button` 等控件。长路径会省略显示，悬停可查看全文，右侧图标按钮保留固定空间。属性默认左侧标签、右侧控件，窄面板自动改为上下排列。[主题](ui/editor_style.cpp) 统一颜色、间距和圆角。链接 `vulcal_editor_lib` 后可直接包含 `<IconsLucide.h>`，例如 `ui.button(ICON_LC_ROTATE_CCW "  Reset")`。

### 编辑与操作的先后顺序

- `ui.changed()` 汇总属性、文本框和 `custom` 的写入。`ui.edit_state()` 还记录当帧的开始、结束和 Esc 取消信号。文本框按 Esc 恢复原文时，恢复本身也可能算一次写入。普通按钮点击不会自动标记文档为已修改。这些信号不等同于撤销历史。
- 需要操作按钮时，按本次绘制的目标构造 [UIActions](ui/operator_ui.h)，例如 `editor::UIActions actions(registry, editor::EditorContext(session, entity));`，再用 `editor::UILayout ui(types, actions);` 或 `editor::UILayout ui(actions);`。`ui.action("script.assign", true)` 绘制仅图标按钮，点击只记录操作 ID，不在 Drawer 里执行。
- 注册面板收到的 `UILayout` 已带有当前窗口的 `UIActions`。[Inspector](panels/inspector_panel.cpp) 先完成组件草稿提交和遍历，再由 Workspace 关闭窗口作用域并调用 `execute_pending()`。资源导入和脚本选择会在执行前重新检查编辑模式、项目、目标实体和组件，防止选择变化时修改其他实体。不要从 Drawer 直接增删组件或切换场景。

## 状态与生命周期

| 入口 | 职责 |
| --- | --- |
| [EditorSession](core/editor_session.h) | 持有项目、Schema、选择、编辑文档与 Play 会话，提供当前活动场景 |
| [SceneDocument](services/scene_document.h) | 创建、打开、保存场景，修改实体和组件，记录修订号和保存点 |
| [Selection](services/selection.h) | 验证当前场景中的实体句柄，在编辑场景与 Play 副本之间按 UUID 恢复选择 |
| [PlaySession](services/play_session.cpp) | 创建播放副本，项目有脚本根目录时启动脚本，退出时在释放场景前停止脚本 |
| [ProjectSession](project/project_session.cpp) | 准备新项目，成功后切换资产缓存和活动文档 |
| [内置插件](plugins/builtin_plugins.cpp) | 注册项目、场景、重置布局与 Gizmo 操作，以及相应的菜单和工具栏项 |
| [Workspace](workspace/workspace.h) | 组织菜单、工具栏、停靠窗口、面板区域与状态栏，保存窗口显隐，派发面板请求 |
| [EditorLayer](editor_layer.cpp) | 装配服务和插件，驱动帧循环、渲染与拾取 |

原来从 `layer.context()` 获取长期状态的代码改用 `layer.session()`。例如 `layer.session().schema()` 用于注册项目组件，`layer.session().document().create_entity()` 用于创建实体。组件注册应在场景加载之前完成。具体示例见[反射文档](../vulcal_engine/reflection/README.md)。

每个 `EditorRegistry` 持有一个工作区。目前支持静态 C++ 插件，尚不支持多套工作区预设切换、Undo/Redo、Lua 编辑器插件或动态库加载。

## 验证

在仓库根目录执行以下命令。图形测试需要开启 `BUILD_GRAPHICS_TESTS`。Linux 下可通过独立 X11 显示避免桌面抢走视口输入焦点。

```bash
cmake --preset linux-debug -DBUILD_GRAPHICS_TESTS=ON
cmake --build --preset linux-debug --parallel 4
SDL_VIDEO_DRIVER=x11 xvfb-run -a ctest --test-dir build/linux-debug/tests/editor --output-on-failure
./build/linux-debug/bin/vulcal_editor
```

本机的 Xvfb 与桌面图形环境在调试线条的像素读回和 Uniform Buffer 对齐测试上有差异。可按以下两组覆盖全仓用例。

```bash
SDL_VIDEO_DRIVER=x11 xvfb-run -a ctest --test-dir build/linux-debug -E '^RHIRenderingTest\.' --output-on-failure
ctest --test-dir build/linux-debug -R '^RHIRenderingTest\.' --output-on-failure
```

建议优先检查[注册回滚与隔离](../tests/editor/registry.cpp)、[右键目标与选择](../tests/editor/panels.cpp)、[脚本启动失败](../tests/editor/play.cpp)以及[真实编辑器层的菜单和快捷键](../tests/editor/layer.cpp)。手动验证可以从默认场景开始，选中 Camera 后右键 Sun 并复制，检查选中项是否变成 Sun 的副本。接着按 `Ctrl+D` 再复制一次，进入 Play 后确认复制项已禁用。

检查界面时，启动后直接选中 Sun，确认 Light 的色块与 RGB 值一致。缩窄 Inspector，检查标签换行、XYZ 轴标记和组件标题的 `…` 菜单。编辑实体名后按 Esc，应恢复原名。再从 File 新建项目，在 Build Settings 中检查长路径、重置和取消，确认取消不会写回项目配置。

检查工作区时，调整 Inspector 的宽度，关闭它并重启。确认它仍处于关闭状态，从 View 重新打开后应保留原宽度。将主窗口缩到 540 px 宽，在标签页中切换 Inspector 和 Viewport，再放大，检查原有停靠位置。最后点击工具栏 Play、Stop 和 Reset Layout，检查状态栏、控件可用性和默认布局。
