# Vulcal Editor 开发与 Review 指南

编辑器源码和入口都在 `apps/vulcal_editor/`，由 [CMake](CMakeLists.txt) 划分为三个目标。`vulcal_editor_state` 提供编辑会话和场景文档，关闭 `BUILD_APPS` 后仍可进行无窗口测试。`vulcal_editor_lib` 在其上接入 ImGui、面板和插件。可执行目标 `vulcal_editor` 的 [main.cpp](main.cpp) 只负责创建应用和挂载 `EditorLayer`。独立播放器继续直接使用引擎。

## 从复制实体看一次完整操作

1. [EntityPlugin](plugins/entity_plugin.cpp) 注册 `entity.duplicate`，将它接到 `hierarchy.entity` 右键菜单和 `Ctrl+D`。
2. [HierarchyPlugin](panels/hierarchy_panel.cpp) 将右键行对应的实体传给 [EditorContext](core/editor_context.h)。快捷键不传显式目标，使用当前选择。右键打开菜单本身不改变选择。
3. [菜单和快捷键](ui/operator_ui.cpp) 查询同一份注册数据。相机捕获、文本输入、活动控件和弹窗会阻止全局快捷键。菜单使用 Operator ID 建立 ImGui 控件 ID，显示名可以独立修改。
4. [Workspace](workspace/workspace.cpp) 在 Hierarchy 窗口绘制结束后执行操作。[EditorRegistry](core/editor_registry.cpp) 在执行前再次检查 `poll`。Play 期间、目标失效或存在 Environment 组件时禁止复制。显式目标失效时不会退回到选中项。
5. `entity.duplicate` 声明了 `TransactionPolicy::Scene`。[SceneDocument](editing/scene_structure.cpp) 使用会话的 Schema 复制实体并选中副本。成功后 **Edit** 菜单显示 `Undo Duplicate Entity`。重做按 UUID 恢复副本，不会重新执行插件。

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

`push_layer` 同步调用 `on_attach()` 并安装内置插件。引用已注册操作的扩展应在对应提供者之后注册。`menu` 和 `popup` 的第三个参数控制是否在项目前插入分隔线。现有主菜单为 `File`、`Edit`、`Scene` 和 `View`。传入新名称会创建主菜单。Hierarchy 已提供 `hierarchy.entity` 和 `hierarchy.blank` 两个弹出菜单。

### 注册和调用约定

- `EditorRegistry` 绑定一个 `EditorSession`。插件 ID 和操作 ID 分别唯一。同一菜单内不允许重复引用同一操作，全局按键组合也必须唯一。发生冲突或注册函数抛出异常时，注册表不会留下部分条目。
- 插件实例地址稳定，回调可以捕获 `this`。通过构造参数借用的服务需要比插件活得更久。临时 `PluginRegistration` 只在注册期间有效。注册表回滚覆盖注册项，插件持有的资源由插件析构负责。
- `poll_` 和 `checked_` 应当只查询状态。`execute_` 返回 `Finished`、`Cancelled` 或 `Disabled`。调用未知 ID 会抛出异常。工作区通过 `registry.interaction().run_guarded()` 将执行异常交给标准错误界面。绘制菜单时遇到状态查询异常会禁用相应条目，悬停可查看错误。
- 在回调之外调用 `remove_plugin(id)`。仍被其他插件引用时，先移除依赖方。编辑器关闭时按注册逆序清理。注册表变更后应重新查询 `find()`、`find_window()` 的结果和菜单、按键、窗口、面板、工具栏视图。
- `EditorContext` 只在本次调用期间借用。需要跨帧跟踪实体的工具应在当前场景中重新解析 UUID。场景切换、进入和退出 Play 都可能改变实体所在的场景。

## 参数化 Operator：交互调用与直接执行

[定义](operators/operator.h)跟随插件注册一次，[调用](operators/operator_invocation.h)每次拥有一份新的原生参数。简单命令仍写 `r.add_operator({...})`。有参数时使用可默认构造、可移动的 C++ 结构体。下面的插件只声明字段，不需要编写窗口、按钮、撤销逻辑或 ImGui 代码。

```cpp
#include "vulcal_editor/core/editor_registry.h"

struct RenameTools {
    static constexpr auto id = "tools.rename";
    struct Params { std::string name_; };

    void register_editor(editor::PluginRegistration& r) {
        using namespace editor;
        using vulcal::scene::TagComponent;
        r.parameter_types().type<Params>("Rename").property("name", &Params::name_);
        r.add_operator<Params>({
            .id_ = "tools.rename_entity",
            .label_ = "Rename Entity",
            .poll_ = [](const EditorContext& ctx) { return bool(ctx.target_entity()); },
            .execute_ = [](const EditorContext& ctx, const Params& p) {
                ctx.document().set_component(ctx.target_entity(), TagComponent{ p.name_ });
                return OperatorResult::Finished;
            },
            .transaction_ = TransactionPolicy::Scene,
            .invoke_ = Invoke::PropertiesDialog,
            .prepare_ = [](const EditorContext& ctx, Params& p) {
                p.name_ = ctx.target_entity().get_component<TagComponent>().name_;
                return true;
            },
            .ready_ = [](const EditorContext&, const Params& p) { return !p.name_.empty(); },
            .confirm_label_ = "Rename",
        });
        r.popup("hierarchy.entity", "tools.rename_entity");
    }
};
```

注册 `registry.add_plugin<RenameTools>()` 后，以下三种调用共用同一个 `execute_`。按需要选择**其中一种**：

```cpp
auto ctx = registry.context(entity);
registry.invoke("tools.rename_entity", ctx);                                // 用当前名称初始化对话框
registry.invoke("tools.rename_entity", ctx, RenameTools::Params{ "Sun" });   // 用预设替代 prepare_，仍显示对话框
registry.execute("tools.rename_entity", ctx, RenameTools::Params{ "Sun" });  // 直接提交，不打开 UI
```

- **调用入口**：[菜单、快捷键和普通按钮](ui/operator_ui.cpp) 使用 `invoke`。默认 `Invoke::Execute` 在 `prepare_` 后立即执行；文件选择取消时让 `prepare_` 返回 `false`。`Invoke::Confirm` 显示确认提示，`Invoke::PropertiesDialog` 显示参数表单。`execute` 跳过准备和对话框，不传参数时使用默认构造的值。两条路径都检查 `poll_` 和 `ready_`，错误的参数类型抛出 `std::invalid_argument`。
- **参数 UI**：`r.parameter_types()` 只属于当前插件，卸载后自动释放，不修改 `SceneSchema`。默认表单通过借用的 `ValueRef` 调用 `ui.properties`。自定义 `.draw_ = [](UILayout& ui, const EditorContext& ctx, Params& p) { ... }` 可替代反射布局。`prepare_` 和 `draw_` 只修改草稿；真正的文档修改放在 `execute_`。不要把 `EditorContext`、实体句柄、`ValueRef` 或临时字符串视图放入参数。
- **等待与取消**：每个注册表同时最多一个待确认操作。`invoke` 返回 `Pending` 表示尚未执行；另一个弹窗请求返回 `Disabled`。宿主每帧调用 `draw_dialogs()`，无界面测试可调用 `pending_operator()`、`confirm_operator()` 和 `cancel_operator()`。Esc 或取消直接销毁草稿，不开启事务；确认时才进入事务。执行抛出异常时回滚场景事务，保留草稿并显示内联错误。
- **目标与生命周期**：[派发器](operators/operator_dispatch.cpp) 在等待前记录文档代次和目标 UUID，恢复时重新解析，空目标也不会转向新选择。普通编辑和撤销不改变代次；换场景、换项目或切换 Play 使旧调用失效。卸载所属插件会在销毁定义前释放调用；被依赖关系拒绝的卸载不会打断它。
- **标准能力**：注册表派发的回调和 `registry.context()` 提供 `ctx.operators()` 与 `ctx.interaction()`。后者提供 `files.open_file`、`files.save_file`、`files.pick_folder` 和 `report_error`。独立构造的 `EditorContext(session)` 可作为派发输入，但它本身没有宿主。资源缓存、构建工具等长期依赖通过插件构造参数传入，不放进 Context。

## F3 命令搜索与操作选择菜单

按 **F3** 或选择 **Edit → Command Search**，输入操作名称、稳定 ID、分类或描述。可以用空格分隔多个词，英文匹配忽略 ASCII 大小写。例如 `new project` 和 `project.new` 都能找到新建项目。用 ↑ / ↓ 循环选择可用项，Enter 或鼠标点击运行，Esc 关闭。灰色条目当前不可用。悬停可查看完整标题、ID、描述及状态查询异常。编辑文本、操控相机或已有弹窗时，全局 F3 会让出输入。

[CommandSearchPlugin](plugins/command_search_plugin.cpp) 通过 `r.add_operator`、`r.menu` 和 `r.bind` 注册。其他插件只要注册操作，就能被[搜索](plugins/command_search.cpp)发现。没有菜单的 `script.assign` 和窗口自动生成的 `view.inspector` 都可以直接搜索。同一操作有多个入口时只显示一次。分类取首个主菜单名，缺省时使用 ID 的前缀。

- `ctx.operators().operators()` 按注册顺序返回只读视图。在当前绘制期间使用 `operator_state(registry, ctx, op)` 查询可用性、勾选状态和动态标题，`registry.shortcut(op.id_)` 提供快捷键。状态查询应当无副作用，某一项抛错只会禁用该项。
- `registry.revision()` 在成功发布插件变更或清空后更新。视图和其中的指针只借用到下次变更。搜索草稿只保留输入文本、选中 ID 和注册表版本。列表刷新或选中项失效的当帧会忽略 Enter，以免把按键交给替换后的同名操作。
- 搜索沿用打开时的文档和目标。搜索 `entity.create` 并执行后，重新打开搜索可以看到 `Undo Create Entity`。选择 `project.new` 会进入已有参数表单，选择 `project.open` 会调用文件选择器。关闭搜索本身不会生成撤销记录。

### 为插件添加操作选择菜单

`Invoke::ActionMenu` 适合从一组已有操作中选择下一步。下面的代码可放进插件的 `register_editor(PluginRegistration& r)`，通过 F3 搜索 `tools.project` 即可打开。

```cpp
using namespace editor;
r.add_operator({
    .id_ = "tools.project",
    .label_ = "Project Actions",
    .invoke_ = Invoke::ActionMenu,
    .draw_ = [](UILayout& ui, const EditorContext&) {
        ui.action("project.new");
        ui.action("project.open");
    },
});
```

菜单必须提供 `draw_`，可用原生参数保存筛选等交互状态。省略 `execute_`、`ready_` 和场景事务策略。宿主在选择后先释放菜单草稿并退出 ImGui 弹窗，再派发 `ui.action()` 记录的请求。普通按钮走 `invoke`，显式参数预设沿用 `execute`。选择的操作负责校验和事务。直接对菜单调用 `execute` 返回 `Disabled`。需要自定义列表时，可像搜索插件一样在绘制期间用 `ui.actions().defer(id, ctx.target_entity())` 提交选择，避免在当前弹窗中直接打开另一个弹窗。

## 内置插件的使用方式

原先通过 `layer.actions()` 调用的工作流已改用 `layer.registry()`。例如包含 `plugins/builtin_plugins.h` 后，可以通过 `registry.execute("project.new", registry.context(), editor::NewProjectParams{ directory, "Demo" })` 在已有目录创建项目。打开场景、另存为、导入资源和选择脚本都接受 `editor::FileParams{ path }`。`scene.save` 在无文件名时仅通过 `invoke` 询问路径，直接执行不会弹出系统窗口。

- [ProjectPlugin](plugins/project_plugin.cpp) 管理项目创建与打开；[BuildPlugin](plugins/build_plugin.cpp) 使用 `BuildSettingsParams` 编辑启动场景与输出路径，并通过可替换的 `BuildPlugin::Tools` 启动外部工具。
- [ScenePlugin](plugins/scene_plugin.cpp) 管理场景文件与 Play；[AssetPlugin](plugins/asset_plugin.cpp) 在文件选择返回后重新验证目标、选择和组件。撤销只恢复场景引用，不删除已导入文件。
- [EntityPlugin](plugins/entity_plugin.cpp) 的默认创建命令和 `ui.action("entity.create", editor::CreateEntityParams{ "Sun" })` 共用同一事务。带参数的按钮在窗口遍历结束后直接执行；同一窗口中多次绘制同一操作时用 `ui.group` 区分 ID。

### 用 Console 调试脚本

用顶栏的 `+` 将 Layout 复制为 Debug。在 Debug 中打开 **View → Console**，在搜索框输入 `script`，然后运行有 Lua `Log.*` 输出的项目。切回 Layout 可以继续用完整视口编辑；再回到 Debug，就能看到这段时间里匹配的日志。Console 默认关闭，也可以用工具栏右侧的终端图标、**F3** 搜索 `view.console` 或按 <kbd>Ctrl</kbd> + <kbd>`</kbd> 切换。它只查看日志，不执行命令。

- 搜索匹配消息正文中的连续文本，忽略 ASCII 字母大小写。在搜索框按 Esc 清空。四个级别按钮分别控制 Debug/Trace、Info、Warning、Error/Critical，第一组默认隐藏。计数是筛选前各组的条数。
- 悬停查看完整消息。选中后按 `Ctrl+C` 或右键 **Copy Entry** 复制单条；**Copy Filtered Logs** 复制所有匹配项，保留多行内容。时间戳开关同时影响显示和复制。
- 开启自动滚动时，列表在底部跟随新消息。向上翻阅时不会跳回底部，滚回底部即可继续跟随。**Clear Console** 清空所有工作区共享的会话日志，不删除日志文件。

[ConsolePlugin](plugins/console_plugin.cpp) 在编辑器主线程订阅默认同步 logger。窗口关闭时仍接收日志，但不会补录插件加载前或被 logger 级别过滤的消息，也不改变终端和文件输出。[ConsoleLog](plugins/console_log.h) 仅在内存中保留最近的消息（默认 2048 条，可在 Preferences 调整），每条正文最多 8192 字节，超长时在 UTF-8 字符边界截断。卸载插件或退出编辑器时释放这些记录。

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

- **窗口**：`r.window` 自动注册 `view.<窗口 ID>` 操作和 View 菜单项。窗口和面板 ID 各自全局唯一，仅使用英文字母、数字、`.`、`_` 和 `-`。更改标题或图标时保持 ID 不变，以保留停靠位置。`DockArea` 支持 `Left`、`Center`、`Right`、`Bottom` 和 `Floating`（默认）。
- **底部工具窗口**：新布局中的 `Bottom` 窗口共用底部停靠区，全部关闭时不占空间。给已有布局添加工具时，优先复用同类窗口的停靠区，否则只拆分中央区域，不重建左右面板。已有的停靠或浮动位置优先于默认值。
- **区域**：按 `Header` → `Content`（默认）→ `Footer` 绘制，同一区域按注册顺序排列。`poll_` 为假时隐藏面板，`title_` 非空时生成折叠区。Play 期间 [Inspector](panels/inspector_panel.cpp) 的扩展控件与内置控件一起禁用。像 [Viewport](panels/viewport_panel.cpp) 这样的 `canvas_` 窗口可扩展 Header，但最多有一个 Content，不能添加 Footer。
- **工具栏**：`r.toolbar` 复用已有 Operator 的图标、可用性和执行逻辑，每个操作只能绑定一次。可指定 `ToolbarGroup`（左、中、右）和 `ToolbarStyle`（`Icon`、`Label`、`Positive`、`Destructive`）。宽度不足时先收起文字，再将按钮移入 `…` 菜单。
- **布局**：`registry.workspace()` 提供 `is_open`、`set_open` 和 `reset_layout`。窄窗口临时使用标签页，不覆盖常规停靠布局。**View → Reset Layout** 只恢复各窗口的默认显隐与停靠区域。

## 多工作区与自动保存

[WorkspacePlugin](plugins/workspace_plugin.cpp) 用与其他插件相同的 Operator 和弹窗接口提供以下操作。点击顶栏标签切换；放不下全部标签时，从下拉列表选择。也可以用 **F3** 搜索下表的操作 ID。

| 入口 | 操作 | 效果 |
| --- | --- | --- |
| `+` | `workspace.new` / `workspace.duplicate` | 用默认值新建，或复制指定工作区的布局、窗口显隐和插件状态。成功后切到新工作区。 |
| 标签右键 | `workspace.rename` | 修改显示名，ID、文件名和项目关联不变。 |
| **View → Switch Workspace** | `workspace.switch` | 载入目标、保存当前工作区，再切换。读取或保存失败时保留当前布局。 |
| **View → Save Workspace** | `workspace.save` | 在下一个安全帧间点保存当前工作区；不触发场景保存。 |
| 标签右键 | `workspace.reset` / `workspace.delete` | 确认后恢复默认布局和插件状态，或删除工作区。内置 `layout` 不可删除；删除活动工作区时回到它。 |

[ViewportPlugin](plugins/viewport_plugin.cpp) 按工作区保存 Gizmo 工具、Local/World 和 Debug Lines。[ConsolePlugin](plugins/console_plugin.cpp) 按工作区保存搜索词、四组级别开关、时间戳和自动滚动设置，不保存日志正文。

**工作区不保存场景内容**、选择、撤销栈、视口相机、临时交互或 GPU 资源。切换工作区不会修改场景保存点，也不会替代 `Ctrl+S`。项目只关联上次使用的工作区 ID；多个项目可以共用同一套布局。启动恢复上次的工作区，不自动打开项目。

### 让插件保存自己的设置

插件持有普通 C++ 状态，`r.types()` 注册插件本地反射信息，`r.workspace_state` 每个插件可绑定一个对象。状态必须与插件实例同寿命，能够复制并支持 `noexcept` 移动赋值。注册时的值即默认值。状态修改后调用 `ctx.workspace().mark_dirty()`，不需要插件读写文件。

```cpp
#include "vulcal_editor/core/editor_registry.h"

struct GridTools {
    static constexpr auto id = "tools.grid";
    struct State { bool visible_ = true; } state_;

    void register_editor(editor::PluginRegistration& r) {
        using namespace editor;
        r.types().type<State>("grid.state").property("visible", &State::visible_);
        r.workspace_state(state_, 1);
        r.add_operator({ "grid.toggle", "Grid", {}, [this](const EditorContext& ctx) {
            state_.visible_ = !state_.visible_;
            ctx.workspace().mark_dirty();
            return OperatorResult::Finished;
        }, [this](const EditorContext&) { return state_.visible_; } });
        r.menu("View", "grid.toggle");
    }
};
```

[状态绑定](settings/state_binding.h) 使用反射 YAML 编解码，快照持有数据，不持有反射引用或回调。枚举也需要注册取值。加载时先在默认值的副本上解码，再整体发布；版本不匹配或数据错误时报告错误并回退到该插件的默认值。卸载时捕获状态，缺席插件的快照仍会保留，重新注册同 ID 后恢复。插件状态结构发生不兼容变化时应提高版本号。

### 文件与帧时序

- 默认目录由 `SDL_GetPrefPath("VulcalEngine", "Editor")` 决定，Linux 通常为 `$XDG_DATA_HOME/VulcalEngine/Editor/`，未设置时在 `~/.local/share/` 下。首次启动没有 `session.yaml` 时会尝试导入当前目录的旧 `vulcal_editor.ini`，不会修改原文件。嵌入和测试可用 `EditorLayer(path)` 指定独立根目录，显式传空路径仅在内存中保存。
- [存储格式](workspace/workspace_storage.cpp)带版本号。`session.yaml` 记录有序列表、名称、活动 ID 和项目绝对路径到工作区 ID 的映射。`workspaces/<id>.yaml` 保存窗口显隐、带校验值的 ImGui 布局和按插件 ID 分组的状态。启动时无法读取会话或活动工作区，会提示错误并退回内存模式，不覆盖损坏的文件。
- [工作区切换](workspace/workspace_persistence.cpp)只在 `ImGui::NewFrame()` 之前执行，等待操作草稿、场景交互和停靠拖动结束。代码可用 `registry.execute("workspace.switch", registry.context(), editor::WorkspaceParams{ id })` 提交请求（包含 `plugins/workspace_plugin.h`）；`Finished` 表示已入队，不代表磁盘操作已完成。
- [自动保存](settings/settings_storage.cpp)在主线程用帧时间计时，不创建后台线程。默认在最后一次变更后约 2 秒保存，连续变化最多等待 30 秒。失败则保留脏标记，10 秒后重试，连续失败只弹一次错误。正常退出前再保存一次。每个文件写到同目录临时文件，关闭成功后再重命名替换；两个文件并非同一个原子事务。

## 用户偏好设置（Preferences）

通过 **Edit → Preferences...**、`Ctrl+,` 或 **F3** 搜索 `edit.preferences` 打开。此窗口可以移动、缩放，不参与工作区停靠或恢复。搜索匹配分类、标题、说明、插件 ID、字段名和显示名；窄窗口将分类栏换成下拉框。设置即时生效，**Close** 只是关闭窗口，**Reset Section** 只还原当前插件的用户设置。

| 分类 | 用户偏好（所有项目与工作区共用） | 不受影响的状态 |
| --- | --- | --- |
| Navigation | 编辑器相机移动速度、鼠标灵敏度、滚轮倍率、反转 Y 轴 | 游戏相机和 Gizmo；滚轮临时调速不会写回默认速度 |
| Console | 最多缓存 64–8192 条日志；降低上限会立即丢弃最旧的记录 | 工作区的搜索和筛选、日志文件 |
| Save & Load | 工作区定时自动保存开关、延迟 0.5–30 秒 | 手动保存、切换工作区和正常退出时的保存，以及偏好设置自身的自动保存 |

偏好设置与工作区共用[状态绑定](settings/state_binding.h)和[文件读写](settings/settings_storage.h)，但分别计时、标记变更、处理失败。修改偏好不修改场景，不进入撤销历史。工作区重置不重置偏好。用户目录下的 `preferences.yaml` 在首次修改后写入，格式为顶层版本号与 `plugins` 映射，各插件按稳定 ID 保存自己的 `version` 和 `data`。未安装插件的数据保留。单个插件版本不兼容或验证失败时只对该插件使用默认值，其原始数据受保护，需明确确认重置后才能替换。整个文件无法读取时退回内存模式，不覆盖原文件。

### 注册一个偏好设置区块

与 `r.workspace_state` 一样，对象由插件持有，必须能复制并支持不抛异常的移动赋值。两种绑定可以同时使用，但应绑定不同对象。每个插件最多一个偏好区块；多个插件可以使用同一个分类。每种偏好 C++ 类型只有一个提供者，以便从上下文进行强类型查找。

```cpp
#include "vulcal_editor/core/editor_registry.h"
#include "serialization/attributes.h"

struct SnapPlugin {
    static constexpr auto id = "tools.snap";
    struct Options {
        float step_ = 1.0f;
        bool enabled_ = true;
    } options_;

    void register_editor(editor::PluginRegistration& r) {
        using namespace vulcal::reflect;
        r.types().type<Options>("snap.preferences")
            .property("step", &Options::step_, DisplayName{ "Snap Step" }, Range{ 0.1, 10 })
            .property("enabled", &Options::enabled_, vulcal::serialization::OptionalField{});
        r.preferences(options_, {
            .category_ = "Navigation", .title_ = "Snapping",
            .description_ = "Set the default distance between snap points.",
        }, [](const Options& draft) {
            if (!(draft.step_ >= 0.1f && draft.step_ <= 10)) throw std::invalid_argument("Invalid snap step");
        });
    }
};
```

- 默认通过 `UILayout::properties` 绘制，可复用 `object_drawer<T>` 和 `property_drawer<T>`。例如 [WorkspacePlugin](plugins/workspace_plugin.cpp) 在关闭自动保存时禁用延迟字段。绘制和加载都先操作原生副本，校验成功再整体替换。`Range` 约束控件，不代替文件校验。新增可选字段可用 `OptionalField` 保留默认值，不兼容的格式变化应提高 `.version_`。
- 插件直接读取自己的 `options_`。如需更新派生状态，可设置 `.on_change_`，参见 [ConsolePlugin](plugins/console_plugin.cpp)。通知在初始化、恢复、修改和重置后调用，不用它来校验。其他插件在回调内用 `ctx.preferences().find<SnapPlugin::Options>()` 借用只读指针，提供者缺席时返回空；`get<T>()` 在缺席时抛异常。不要跨帧缓存指针。
- 宿主可以通过 `registry.preferences().set(value)` 或 `reset(plugin_id)` 更新数据，走相同校验和通知。不应直接修改已绑定对象来绕过变更跟踪。卸载设置窗口插件不会卸载提供设置的插件，卸载提供者也不会使窗口持有失效回调。

## 用 UILayout 绘制属性和表单

[UILayout](ui/ui_layout.h) 在当前 ImGui 窗口中即时绘制。每帧为每个编辑目标新建一个布局。普通对象只需要反射注册表，不必成为 ECS 组件，也不必创建 `EditorSession`。下面的 `register_preferences` 在初始化时调用一次，`draw_preferences` 在窗口绘制时调用。

```cpp
#include "vulcal_editor/ui/ui_layout.h"

struct GridOptions {
    bool show_grid_ = true;
    float spacing_ = 1.0f;
};

void register_preferences(vulcal::reflect::Registry& types) {
    using namespace vulcal::reflect;
    types.type<GridOptions>("tools.preferences")
        .property("show_grid", &GridOptions::show_grid_)
        .property("spacing", &GridOptions::spacing_, Range{ 0.1, 10 }, Step{ 0.1 });
}

bool draw_preferences(const vulcal::reflect::Registry& types, GridOptions& prefs) {
    editor::UILayout ui(types);
    ui.properties(prefs);
    return ui.changed();
}
```

按需求选择最小的自定义范围：

1. 默认用 `ui.properties(object)` 按注册顺序绘制。优先用 `DisplayName`、`Range`、`Step`、`Color`、`Hidden` 和 `ReadOnly` 配置字段。
2. 要改变顺序或做条件布局，用 `ui.prop(prefs, "show_grid")` 和 `ui.enabled(prefs.show_grid_, [&](auto& body) { body.prop(prefs, "spacing"); })`。`row` 默认分两列，`column` 把多个控件放进一列，`group` 还提供稳定 ID。绘制多个同类型对象时，用不同的组 ID 隔离控件状态。
3. 需要在多个窗口复用时，用 `PluginRegistration::object_drawer<T>` 注册对象布局，或用 `property_drawer<T>` 替换单个字段。传入 `UILayout ui(types, &registry)` 启用这些插件。每种对象和每个“类型 + 字段名”只能注册一个对应的 Drawer。卸载插件后自动恢复默认绘制。见[计时器示例](../../vulcal_engine/reflection/README.md#局部自定义绘制)和[内置组件](plugins/component_drawers.cpp)。
4. 只有通用控件不足时才用 `ui.custom(...)` 绘制原生 ImGui，回调返回是否实际写入。插件负责配平自己打开的 ImGui 栈。`UILayout`、`PropertyField` 和借用的 `ValueRef` 都不应跨帧保存。

不涉及反射的独立表单直接用 `editor::UILayout ui;`。[New Project](plugins/project_plugin.cpp) 和 [Build Settings](plugins/build_plugin.cpp) 使用调用持有的草稿，复用 `input_text`、`value_with_tools`、`primary_button` 等控件。长路径会省略显示，悬停可查看全文，右侧图标按钮保留固定空间。属性默认左侧标签、右侧控件，窄面板自动改为上下排列。[主题](ui/editor_style.cpp) 统一颜色、间距和圆角。链接 `vulcal_editor_lib` 后可直接包含 `<IconsLucide.h>`，例如 `ui.button(ICON_LC_ROTATE_CCW "  Reset")`。

### 编辑与操作的先后顺序

- `ui.changed()` 汇总属性、文本框和 `custom` 的写入。`ui.edit_state()` 还记录当帧的开始、持续激活、结束和 Esc 取消信号。文本框按 Esc 恢复原文时，恢复本身也可能算一次写入。普通按钮点击不会自动标记文档为已修改。这些信号不等同于撤销历史。
- 需要操作按钮时，按本次绘制的目标构造 [UIActions](ui/operator_ui.h)，例如 `editor::UIActions actions(registry, editor::EditorContext(session, entity));`，再用 `editor::UILayout ui(types, actions);` 或 `editor::UILayout ui(actions);`。`ui.action("script.assign", true)` 绘制仅图标按钮，点击只记录操作 ID，不在 Drawer 里执行。
- 注册面板收到的 `UILayout` 已带有当前窗口的 `UIActions`。[Inspector](panels/inspector_panel.cpp) 先完成组件草稿提交和遍历，再由 Workspace 关闭窗口作用域并调用 `execute_pending()`。资源导入和脚本选择会在执行前重新检查编辑模式、项目、目标实体和组件，防止选择变化时修改其他实体。不要从 Drawer 直接增删组件或切换场景。

## 事务与 Undo / Redo

[HistoryPlugin](plugins/builtin_plugins.cpp) 把 `edit.undo` 和 `edit.redo` 同时注册到 **Edit** 菜单、工具栏和 `Ctrl+Z` / `Ctrl+Shift+Z`。菜单和悬停提示通过 `Operator::context_label_` 显示当前动作，例如 `Undo Move Entity`。文本框激活时优先使用本地撤销。

### 插件怎样写入场景

一次 `SceneDocument` 调用通常就是一步历史。创建、删除、复制实体，增删组件，使用 `set_component` 替换值（包括 `TagComponent` 改名），或用 `edit_component` 编辑独立草稿，都不需要手写撤销逻辑。直接写 `Scene`、`Entity` 或 EnTT 不会被跟踪，不能和文档操作混用来实现可撤销编辑。

**同步的场景操作**可以声明 `TransactionPolicy::Scene`，由注册表统一管理事务。比如在 `register_editor` 中注册一次创建三盏灯的操作：

```cpp
using namespace editor;
using namespace vulcal::scene;
r.add_operator({
    .id_ = "tools.create_lights",
    .label_ = "Create Lights",
    .execute_ = [](const EditorContext& ctx) {
        auto& doc = ctx.document();
        for (const char* name : { "Key", "Fill", "Rim" }) {
            auto entity = doc.create_entity();
            doc.set_component(entity, TagComponent{ name });
            doc.add_component<LightComponent>(entity);
        }
        return OperatorResult::Finished;
    },
    .transaction_ = TransactionPolicy::Scene,
});
r.menu("Scene", "tools.create_lights");
```

- 在 `poll` 和实际派发时都要求 `session.can_edit_scene()`。`Finished` 提交所有文档修改，以 `label_` 命名；`Cancelled`、`Disabled` 和异常都回滚本次修改。异常仍交给上层报告。重做只回放记录，即使卸载该操作插件也不需要它的回调或参数。**重新执行**与**重做**是两件事。
- 默认 `TransactionPolicy::None` 不加外层事务，单次文档调用仍有自己的历史。打开文件、构建、Play、Undo/Redo、切换窗口等不要声明场景事务。它不负责回滚磁盘、副进程、插件私有状态或单独的选择变化。
- 非 Operator 代码可用 `doc.transaction("Create Lights", [&] { /* 文档调用 */ });`。无返回值表示正常退出就提交；需要主动取消时返回 `editor::EditDecision::Cancel`，成功路径返回 `editor::EditDecision::Commit`。不接受 `bool` 或 `OperatorResult` 等其他回调结果，避免静默丢失取消信号。
- 嵌套事务使用最外层名称。取消或异常退出只逆序回滚该层的修改，外层可继续。事务内不能保存、替换文档、进入 Play 或开启跨帧预览。空操作、取消和成功回滚不截断重做分支。撤销后提交新操作才会丢弃原分支。
- 每个会话独立保留最近 100 个事务，可用 `editor::EditorSession session{ 250 };` 调整。`scene_revision()` 只增不减，预览和回放也会使它变化；`scene_dirty()` 比较当前历史状态和最近一次成功保存的状态，并计入尚未提交的预览。撤销到保存点会清除星号，分支相同深度不代表同一个状态。
- 切换场景或项目成功后清空历史；Play 使用独立副本，期间不能编辑或回放，Stop 后保留编辑历史。选择本身不入栈，创建、复制、删除会按 UUID 恢复选择和实体身份。重建后的 EnTT 句柄可能改变。撤销导入或脚本选择只恢复组件引用，不回滚磁盘文件。

### 恢复失败时怎么办

撤销或重做失败时，历史会尝试补偿本次已执行的记录。补偿成功则游标不动，可修复原因后再试。**事务回滚失败或补偿自身失败**时，不能假定场景与历史仍一致：`doc.history_faulted()` 为真，保留未保存标记，禁止编辑、保存、Play 和历史回放。状态栏提示重新打开或新建场景。只有成功替换场景或项目后才恢复正常；这会放弃原文档中未保存的内容。独立使用 `EditHistory` 时，须先恢复数据，再用 `clear()` 建立新基线。

### 连续编辑

Inspector 已将 `UILayout::edit_state()` 接到文档。普通 Drawer 只需要修改传入的草稿并准确报告变化。自定义视口工具可以像 [Gizmo](panels/viewport_panel.cpp) 一样，每帧传入相同的工具 ID、当前值和交互状态（包括松开鼠标的那一帧）：

```cpp
doc.set_component(entity, transform, { .source_ = "tools.move", .active_ = dragging,
    .cancelled_ = escape_pressed, .label_ = "Move Entity", .owner_ = "tools.viewport" });
```

松开时提交一步，Esc 恢复起点且不入栈；工具应在松开鼠标前忽略取消后的移动。`EditorLayer` 每帧调用 `end_edit_frame()`，控件消失或窗口关闭时自动结束这种手势。`source_` 区分控件，`owner_` 填插件 ID。卸载该插件或本次编辑实际用到的 Inspector Drawer 时默认提交；卸载无关插件、依赖校验失败均不打断编辑。

**多实体、多组件或等待输入的工具**可在插件中保存一个可移动、不可复制的 `editor::SceneInteraction`。下面的 `a`、`b` 是在当前场景按 UUID 重新解析的实体；它们、`EditorContext`、`ValueRef` 都不要跨帧保存。

```cpp
// 插件成员；id 是该插件的静态 ID。
editor::SceneInteraction move_;

void begin_move(const editor::EditorContext& ctx) {
    move_ = ctx.document().begin_interaction("Move Pair", id);
}

void update_move(vulcal::scene::Entity a, vulcal::scene::Entity b,
                 const vulcal::scene::TransformComponent& transform_a,
                 const vulcal::scene::TransformComponent& transform_b,
                 bool escape_pressed, bool released) {
    if (!move_.active()) return;
    if (escape_pressed) return move_.cancel();
    move_.set_component(a, transform_a);
    move_.set_component(b, transform_b);
    if (released) move_.commit();
}
```

- 文档同一时间只持有一个预览。每个 UUID 和组件键只保存起点和最新快照；能比较时，回到原值的目标不入栈。`move_.edit_component(...)` 也可用于独立草稿。工具内只修改已有组件，增删实体或组件请使用同步事务。
- 显式工具可以跨越没有输入的帧，不会跨帧持有事务。提交只生成一步；取消、更新失败或放弃句柄会恢复整组修改。所属插件卸载时默认取消；需要保留结果时给 `begin_interaction` 的第三个参数传 `editor::EditDecision::Commit`。不要把交互启动放进 `TransactionPolicy::Scene` 的回调。
- 切换选择、写盘、进入 Play、开始其他编辑会提交当前预览。成功替换场景时丢弃旧预览。旧句柄的 `active()` 返回假，`commit()` / `cancel()` 不会影响新工具，继续写入会报错。

### 快照与所有权

[组件快照](../../vulcal_engine/scene/component_snapshot.h) 只提供恢复和比较。历史用实体 UUID 和组件的 Schema 键定位目标，不保留 `Entity`、`ValueRef`、组件指针或插件回调。没有新增拥有对象的反射 `Value`，也不会为撤销序列化 YAML 或复制整个场景。删除实体时只捕获该实体的名称、UUID 和已注册组件。

`schema.component<T>(...)` 默认为可复制构造且可移动赋值的组件保存原生副本，包括未反射和 `Transient` 的数据。**可复制并不保证副本独立**。含指针、共享可变数据或外部资源的组件，应自行指定策略，或用 `component<T, void>` 禁用快照。策略返回的状态必须独立拥有数据，不能借用原对象；`restore` 应能可靠恢复每一个合法快照，赋值失败不能留下部分修改。可比较的快照状态还能排除无变化的提交。例如：

```cpp
struct Cache { std::unique_ptr<int> data_ = std::make_unique<int>(0); };
struct CacheSnapshot {
    static int capture(const Cache& cache) { return *cache.data_; }
    static Cache restore(int value) { return { std::make_unique<int>(value) }; }
};
session.schema().component<Cache, CacheSnapshot>("game.cache", "cache");
```

策略也用于生成独立草稿和复制组件，不替代场景文件的序列化配置。没有快照能力的组件在 Inspector 中只读，文档拒绝修改、移除或复制；删除含有此类组件或未注册组件的实体也会明确失败。

## 状态与生命周期

| 入口 | 职责 |
| --- | --- |
| [EditorSession](core/editor_session.h) | 持有项目、Schema、选择、编辑文档与 Play 会话，提供当前活动场景 |
| [SceneDocument](services/scene_document.h) | 创建、打开、保存场景，修改实体和组件，管理交互预览、修订号、撤销历史和保存点 |
| [SceneInteraction](editing/scene_interaction.h) | 工具持有弱句柄，[文档](editing/scene_interaction.cpp) 管理预览、来源、快照和收尾 |
| [EditHistory](history/edit_history.h) | 合并事务，管理撤销、重做和保存点；不依赖 Scene、ECS、反射或 ImGui |
| [Selection](services/selection.h) | 验证当前场景中的实体句柄，在编辑场景与 Play 副本之间按 UUID 恢复选择 |
| [PlaySession](services/play_session.cpp) | 创建播放副本，项目有脚本根目录时启动脚本，退出时在释放场景前停止脚本 |
| [ProjectSession](project/project_session.cpp) | 准备新项目，成功后切换资产缓存和活动文档 |
| [EditorRegistry](core/editor_registry.h) | 原子发布插件贡献，管理操作定义、当前调用和插件生命周期 |
| [标准交互](core/editor_interaction.h) | 可注入的文件选择与错误报告；[操作对话框](dialogs/operator_dialog.cpp) 统一绘制确认和参数 UI |
| [CommandSearchPlugin](plugins/command_search_plugin.cpp) | 从操作注册表生成 F3 搜索结果，复用操作选择菜单和标准派发 |
| [HistoryPlugin 与 ViewPlugin](plugins/builtin_plugins.cpp) | 注册编辑历史、重置布局与相应的菜单和工具栏项 |
| [ViewportPlugin](plugins/viewport_plugin.cpp) | 持有视口面板、Gizmo 操作、相机输入、场景渲染、调试线和拾取 |
| [ConsolePlugin](plugins/console_plugin.cpp) | 持有日志订阅、会话缓冲和当前工作区的筛选设置，卸载时解除订阅 |
| [Preferences](settings/preferences.h) | 管理用户设置的绑定、只读查询、校验和独立保存，不拥有插件的 C++ 配置对象 |
| [PreferencesPlugin](plugins/preferences_plugin.cpp) | 贡献设置入口、分类、搜索、属性界面和重置操作 |
| [WorkspacePlugin](plugins/workspace_plugin.cpp) | 贡献工作区标签、右键菜单和工作区操作 |
| [Workspace](workspace/workspace.h) | 管理工作区目录与快照、调度帧间切换与保存，组织菜单、工具栏、停靠窗口、面板和状态栏 |
| [EditorLayer](editor_layer.cpp) | 装配服务和插件，调度帧循环和图形提交，将插件输出交给 ImGui |

原来从 `layer.context()` 获取长期状态的代码改用 `layer.session()`。例如 `layer.session().schema()` 用于注册项目组件，`layer.session().document().create_entity()` 用于创建实体。组件注册应在场景加载之前完成。具体示例见[反射文档](../../vulcal_engine/reflection/README.md)。

每个 `EditorRegistry` 持有一个 `Workspace`，管理多套命名工作区，同一时刻仅一套活动。目前支持静态 C++ 插件，尚不支持跨文档事务、历史持久化、Lua 编辑器插件或动态库加载。

### 输入和渲染扩展

一般插件使用窗口、面板、操作和快捷键即可。需要逐帧输入、特殊顶栏控件或图形资源时可使用 `r.frame_hooks(...)`，按插件注册顺序调用，卸载时连同其他注册项移除。参见 [FrameHooks](core/editor_frame.h) 和 [ViewportPlugin](plugins/viewport_plugin.cpp)。

1. `begin_` 在 ImGui 新帧开始后、绘制工作区前调用。即使窗口隐藏也应重置上一帧的可见性与请求。
2. `menu_bar_` 在主菜单和文档标题之间绘制内联控件，参数为上下文和剩余像素宽度。普通菜单项仍用 `r.menu`。
3. `tool_windows_` 在工作区之后、操作弹窗之前绘制不依赖工作区的工具窗口。普通可停靠窗口仍使用 `r.window`。
4. `input_` 在工作区与弹窗之后运行，返回 `true` 表示占用输入、阻止全局快捷键。其他插件仍有机会释放捕获。
5. `render_` 在 ImGui Pass 之前追加 FrameGraph Pass。把 UI 读取的图像句柄加入 `frame.sampled_`；`EditorRenderFrame` 仅在本次构图期间借用，不要跨帧保存。构图异常会中止整帧，不执行读回。
6. `after_render_` 在成功提交后运行，可处理拾取读回。插件应在析构时释放鼠标和 GPU 资源；宿主先清空插件，再销毁 ImGui 和图形设备。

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

搜索测试覆盖[匹配、排序和动态状态](../../tests/editor/registry.cpp)、[键盘导航、鼠标选择、插件替换和文档失效](../../tests/editor/panels.cpp)以及[真实编辑器层的 F3、Edit 菜单和参数弹窗交接](../../tests/editor/layer.cpp)。手动检查时，先用 F3 搜索 `new project` 打开表单并取消，再搜索 `create entity` 和 `undo create`，确认场景恢复。缩窄窗口后，检查图标、快捷键和长标题裁切。

历史相关测试覆盖[嵌套取消与回滚失败](../../tests/editor/history.cpp)、[Operator 事务与插件卸载](../../tests/editor/registry.cpp)、[多目标交互](../../tests/editor/document_history.cpp)、[组件快照](../../tests/ecs/main.cpp)、[文档保存点和结构恢复](../../tests/editor/document_history.cpp)、[连续编辑与取消](../../tests/editor/panels.cpp)以及[资源引用回放](../../tests/editor/actions.cpp)。手动检查：选中 Sun，拖动 Gizmo，再拖动 Light 的 Intensity。按一次 `Ctrl+Z` 后，位置应保留，强度应恢复，Edit 菜单同时显示 `Undo Move Entity` 和 `Redo Edit Light`。拖动位置时按 Esc，重做仍应可用。

建议优先检查[注册回滚与隔离](../../tests/editor/registry.cpp)、[右键目标与选择](../../tests/editor/panels.cpp)、[脚本启动失败](../../tests/editor/play.cpp)以及[真实编辑器层的菜单和快捷键](../../tests/editor/layer.cpp)。手动验证可以从默认场景开始，选中 Camera 后右键 Sun 并复制，检查选中项是否变成 Sun 的副本。接着按 `Ctrl+D` 再复制一次，进入 Play 后确认复制项已禁用。

检查界面时，启动后直接选中 Sun，确认 Light 的色块与 RGB 值一致。缩窄 Inspector，检查标签换行、XYZ 轴标记和组件标题的 `…` 菜单。编辑实体名后按 Esc，应恢复原名。再从 File 新建项目，在 Build Settings 中检查长路径、重置和取消，确认取消不会写回项目配置。

工作区测试覆盖[定时、损坏文件、迁移、插件卸载和跨启动恢复](../../tests/editor/workspace.cpp)以及[实际停靠、命令弹窗、视口工具和项目关联](../../tests/editor/layer.cpp)。手动验证时，使用独立用户目录，避免改动常用布局：

```bash
editor_test_dir="$(mktemp -d)"
XDG_DATA_HOME="$editor_test_dir" ./build/linux-debug/bin/vulcal_editor
```

用 `+` 复制 Layout 为 Debug，关闭 Hierarchy，改为旋转工具和 World。切回 Layout，再切到 Debug，确认工具和窗口各自恢复。等 2 秒后检查工作区文件，再退出并用**同一目录**重启。缩窄到 540 px 再放大，确认临时标签页没有覆盖停靠布局。最后比较 **Reset Layout** 和 **Reset Workspace**：只有后者会恢复插件默认值。

Console 测试覆盖[缓冲上限、筛选、订阅回滚和状态恢复](../../tests/editor/console.cpp)以及[底部停靠、Lua 日志、跨工作区复制和自动滚动](../../tests/editor/layer.cpp)。手动验证时，在 Debug 打开 Console，搜索 `script`，运行 Snake 示例再停止。切到 Layout 再切回，确认仍能看到启动和停止消息。重启后应恢复搜索词，但不再显示上次运行的消息。

偏好设置测试覆盖[只读查找、注册冲突、版本保护、卸载、自动保存和重试](../../tests/editor/preferences.cpp)，以及[窗口输入、属性编辑、跨工作区、紧凑模式与重启](../../tests/editor/layer.cpp)。手动验证时打开 Preferences 并勾选 Invert Y Axis，搜索 `save delay`，关闭工作区自动保存。切换工作区，退出并重启，确认设置仍生效，但 Preferences 不会自动打开。用 **Reset Section** 恢复各区块，检查场景保存点和撤销菜单保持不变。
