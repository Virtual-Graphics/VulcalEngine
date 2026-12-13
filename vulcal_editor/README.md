# Vulcal Editor 开发与 Review 指南

`apps/vulcal_editor/main.cpp` 负责创建应用和挂载 `EditorLayer`。`vulcal_editor_state` 提供编辑会话和场景文档，可在不创建窗口的情况下测试。`vulcal_editor_lib` 在其上接入 ImGui、面板和插件。独立播放器继续直接使用引擎。

## 从复制实体看一次完整操作

1. [EntityPlugin](plugins/entity_plugin.cpp) 注册 `entity.duplicate`，将它接到 `hierarchy.entity` 右键菜单和 `Ctrl+D`。
2. [HierarchyPanel](panels/hierarchy_panel.cpp) 将右键行对应的实体传给 [EditorContext](core/editor_context.h)。快捷键不传显式目标，使用当前选择。右键打开菜单本身不改变选择。
3. [菜单和快捷键](ui/operator_ui.cpp) 查询同一份注册数据。相机捕获、文本输入、活动控件和弹窗会阻止全局快捷键。菜单使用 Operator ID 建立 ImGui 控件 ID，显示名可以独立修改。
4. Hierarchy 在遍历结束后执行操作。[EditorRegistry](core/editor_registry.cpp) 在执行前再次检查 `poll`。Play 期间、目标失效或存在 Environment 组件时禁止复制。显式目标失效时不会退回到选中项。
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
- 在回调之外调用 `remove_plugin(id)`。仍被其他插件引用时，先移除依赖方。编辑器关闭时按注册逆序清理。注册表变更后应重新查询 `find()` 结果和菜单、按键视图。
- `EditorContext` 只在本次调用期间借用。需要跨帧跟踪实体的工具应在当前场景中重新解析 UUID。场景切换、进入和退出 Play 都可能改变实体所在的场景。

## 状态与生命周期

| 入口 | 职责 |
| --- | --- |
| [EditorSession](core/editor_session.h) | 持有项目、Schema、选择、编辑文档与 Play 会话，提供当前活动场景 |
| [SceneDocument](services/scene_document.h) | 创建、打开、保存场景，修改实体和组件，记录修订号和保存点 |
| [Selection](services/selection.h) | 验证当前场景中的实体句柄，在编辑场景与 Play 副本之间按 UUID 恢复选择 |
| [PlaySession](services/play_session.cpp) | 创建播放副本，项目有脚本根目录时启动脚本，退出时在释放场景前停止脚本 |
| [ProjectSession](project/project_session.cpp) | 准备新项目，成功后切换资产缓存和活动文档 |
| [内置插件](plugins/builtin_plugins.cpp) | 注册项目、场景、窗口显隐、布局与 Gizmo 操作 |
| [EditorLayer](editor_layer.cpp) | 装配服务和插件，驱动帧循环、窗口布局、渲染与拾取 |

原来从 `layer.context()` 获取长期状态的代码改用 `layer.session()`。例如 `layer.session().schema()` 用于注册项目组件，`layer.session().document().create_entity()` 用于创建实体。组件注册应在场景加载之前完成。具体示例见[反射文档](../vulcal_engine/reflection/README.md)。

当前版本支持静态 C++ 操作、主菜单、弹出菜单和全局快捷键。面板、停靠布局和渲染调度仍由 `EditorLayer` 组织。Inspector 继续使用已有的属性绘制机制。统一 UILayout、窗口注册、Undo/Redo、Lua 编辑器插件和动态库加载尚未实现。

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
