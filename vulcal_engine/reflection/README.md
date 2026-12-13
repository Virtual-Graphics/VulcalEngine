# 注册式属性反射

`vulcal::reflect::Registry` 保存显式注册的 C++ 类型描述，不拥有对象实例。类型无需继承基类，使用普通成员指针注册。反射核心只依赖标准库。要让一个组件出现在编辑器中并随场景保存，使用 `scene::SceneSchema::component<T>()`，不用再单独调用 `Registry::type<T>()`。YAML 读写和 ImGui 绘制分别由序列化层和编辑器实现。

```cpp
#include "reflection/registry.h"

#include <cassert>

enum class Mode { Active, Paused };

struct Player {
    float health_ = 100.0f;
    Mode mode_ = Mode::Active;
};

void register_game_types(vulcal::reflect::Registry& registry) {
    using namespace vulcal::reflect;
    registry.type<Mode>("game.mode")
            .value("active", Mode::Active)
            .value("paused", Mode::Paused);

    registry.type<Player>("game.player")
            .display_name("Player")
            .category("Gameplay")
            .property("health", &Player::health_, Range{ 0, 100 }, Script{})
            .property("mode", &Player::mode_);
}

int main() {
    vulcal::reflect::Registry registry;
    register_game_types(registry);

    Player player;
    const auto& type = registry.get("game.player");
    const auto& health = type.get_property("health");
    health.set(player, 80.0f);
    assert(health.get<float>(player) == 80.0f);
    assert(health.attributes().has<vulcal::reflect::Script>());

    // A consumer can select an enum by name without knowing Player or Mode.
    const auto field = type.get_property("mode").bind(player);
    const auto& mode = registry.get(field.type());
    mode.get_value("paused").apply(field);
    assert(mode.enum_name(field) == "paused");
}
```

## 使用约定

- 每个注册表独立。类型 ID 和 C++ 类型在表内一一对应；属性名在所属类型内唯一。枚举名和值也必须一一对应。要持久化时使用显式 ID 和名称，不使用进程内的 `std::type_index`。
- 在初始化阶段完成注册，再通过 `types()`、`properties()`、`values()` 按注册顺序遍历。注册逐项生效，不提供整条调用链的回滚。追加属性或枚举项可能使此前借用的描述失效；不要并发注册和查询。
- `find` / `find_property` 未找到时返回 `nullptr`；`get` / `get_property` 未找到时抛出 `std::out_of_range`。`registry.find(property.type())` 可查属性对应的类型描述，未单独注册的字段类型也能正常读写。
- 访问需要匹配成员所属的 C++ 类型和字段类型。不隐式转换，例如 `float` 请传 `80.0f`，而不是 `80`。读操作返回对象成员的只读引用，引用不能超过成员的生存期。不能写入 `const` 对象、`const` 成员或标记了 `ReadOnly{}` 的属性。
- 属性可附带可复制的元数据类型，类型本身也可通过 `.attribute(...)` 附加元数据。同一描述不能重复同类属性标记。`Range`、`Step`、`Color`、`Script`、`Transient` 等仅供上层解释，反射写入不会自动截断数值。
- 重复注册、空 ID、空成员指针和读写类型不匹配抛出 `std::invalid_argument`；对只读字段的写入抛出 `std::logic_error`。

## 运行时属性访问

`reflect::ValueRef` 借用一个左值，保留其 C++ 类型和写权限。`property.bind(object)` 通过类型检查后解析成员指针，返回对应字段的 `ValueRef`。它不复制对象，也不延长对象的生命周期。对象被销毁、移动，或者 ECS 存储失效后，不要继续使用此前的引用。只读对象或只读属性绑定出的字段始终只读。`object.as_read_only()` 返回同一个对象的只读视图，不影响原视图的写权限。

- 已知字段类型时，可以用 `field.get<float>()` / `field.set(80.0f)`，也可以直接使用 `property.get<float>(player)` / `property.set(player, 80.0f)`。
- 只知道枚举描述时，可以通过 `type.values()` 遍历选项，调用 `entry.name()` 取得名称、`entry.matches(field)` 判断当前值、`entry.apply(field)` 写入选项。所有操作都检查原始枚举类型，不把枚举统一转换为 `int`。

## 用反射读写 YAML

在上面的示例中包含 `serialization/reflected_yaml.h`，在 `main` 末尾加入：

```cpp
const auto node = vulcal::serialization::write_yaml(registry, player);
// {health: 80, mode: paused}
Player restored;
vulcal::serialization::read_yaml(registry, node, restored);
assert(restored.health_ == 80.0f && restored.mode_ == Mode::Paused);
```

适配器按注册顺序读写一层 YAML 映射。键取自 `.property(...)`，枚举名取自 `.value(...)`，与 C++ 成员名和界面显示名无关。改动这些键名或枚举名会影响旧文件。读取时忽略文件中未注册的键，再次保存时不会保留它们。

- 支持 `bool`、`float`、`double`、32/64 位有符号和无符号整数、`std::string`、`glm::vec2/3/4` 以及纹理、网格和材质的 `AssetID`。向量写为流式数组，资源 ID 写为无符号 64 位整数。暂不递归处理结构体或容器。
- 枚举只需在传入的注册表中注册一次。未知名称默认报错，只有标记 `serialization::EnumFallback{ "已注册的名称" }` 的属性会回退到指定值。
- 字段默认必填。`serialization::OptionalField{}` 仅在缺键时保留目标对象上的值，不会吞掉转换错误。`reflect::Transient{}` 使属性完全跳过读写，适合运行时缓存。只读或不支持的字段必须显式标记为 `Transient` 或不注册，否则读写都会报错。
- `read_yaml` 直接更新目标对象，后续字段出错时不回滚已写入的字段。加载到运行中的对象时，先读入临时对象，成功后再替换。字段错误包含类型 ID 和属性名，例如 `vulcal.light.range`。

## 注册项目组件

`scene::SceneSchema` 在普通注册表之上维护场景组件的持久化键和 ECS 访问操作。`scene::scene_schema()` 提供只读的内置配置。独立创建的 `SceneSchema` 已包含所有内置组件，可以继续注册项目自己的枚举和组件，不会改动全局默认配置。

```cpp
#include "scene/scene_schema.h"
#include "scene/scene_serializer.h"

enum class State { Waiting, Running };
struct Timer {
    State state_ = State::Waiting;
    float seconds_ = 0.0f;
};

void register_timer(vulcal::scene::SceneSchema& schema) {
    using namespace vulcal::reflect;
    schema.registry().type<State>("game.timer_state")
            .value("waiting", State::Waiting)
            .value("running", State::Running);
    schema.component<Timer>("game.timer", "timer")
            .display_name("Timer")
            .attribute(ScriptAttachable{})
            .property("state", &Timer::state_, Script{})
            .property("seconds", &Timer::seconds_, Script{}, Range{ 0, 3600 }, Step{ 0.1 });
}

void save_and_load(const std::filesystem::path& path) {
    using namespace vulcal::scene;
    SceneSchema schema;
    register_timer(schema);
    Scene scene;
    auto entity = scene.create_entity("Clock");
    entity.add_component<Timer>().seconds_ = 2.5f;
    SceneSerializer::serialize(scene, path, schema);
    auto loaded = SceneSerializer::deserialize(path, schema);
}
```

`game.timer` 是反射类型 ID，`timer` 是实体下的场景键。键不能为空、不能重复，也不能占用 `id` 或 `name`。组件需非空且能默认构造。`schema.component<T>()` 同时生成 ECS 查找、添加、移除、编辑和复制操作。注册不会给已有实体自动添加组件。

**读写与复制应使用同一套注册配置。** 在编辑器外，使用 `Scene copy(scene, schema)` 和 `scene.duplicate_entity(entity, schema)`。省略 `schema` 或使用普通场景拷贝赋值时只处理内置组件。未注册的组件不会被复制或从文件恢复，再次保存也不会保留它们。

## 接入 Inspector

在编辑器初始化时、打开项目之前调用一次 `register_timer(layer.session().schema())`，其中 `layer` 是 `editor::EditorLayer`。现在可以从 **Add Component → Timer** 添加组件，用下拉框选择状态、拖动或输入秒数，通过标题右侧的 `…` 菜单或右键组件标题移除。这个例子不需要写任何 ImGui 代码。保存、另存、重新打开项目、复制实体和进入 Play 使用同一份注册表。

默认按注册顺序绘制属性。布尔值使用复选框，字符串使用文本输入框，浮点数、32/64 位整数和 `glm::vec2/3/4` 使用拖动控件，已注册的枚举使用下拉框。网格、材质和纹理 ID 默认只显示标签。没有默认控件的字段会显示提示，可为其单独指定绘制函数。

- `DisplayName` 指定显示文本，不改变场景键。`Range` 和 `Step` 控制数字控件的范围与拖动速度；`Color` 将三、四维向量切换为颜色控件。
- `Hidden{}` 标在属性上时，`UILayout` 会跳过该字段，即使显式调用 `ui.prop()` 也不会绘制。标在组件类型上时，Inspector 会隐藏整个面板区块和添加菜单项。`Transient{}` 只影响 YAML，不影响显示或 C++ 拷贝。
- `ReadOnly{}` 或 `const` 字段可见但不可编辑。由于无法从 YAML 写回，需要同时标记 `Transient{}`。Play 模式显示运行时实例，整个 Inspector 只读。

### 局部自定义绘制

要为秒数增加重置按钮，只需注册字段 Drawer。需要根据状态显示秒数时，再注册对象 Drawer。两者可以单独使用，也可以像下面这样组合。注册 `Timer` 后，在编辑器初始化时调用一次 `customize_timer(layer)`。

```cpp
#include "vulcal_editor/editor_layer.h"
#include "vulcal_editor/ui/ui_layout.h"
#include <IconsLucide.h>

struct TimerDrawers {
    static constexpr auto id = "game.timer_drawers";

    void register_editor(editor::PluginRegistration& r) {
        r.property_drawer<Timer>("seconds", [](const editor::PropertyField& field) {
            const bool changed = field.draw_default();
            if (field.ui_.button(ICON_LC_ROTATE_CCW "  Reset") &&
                !field.value_.read_only() && field.value_.get<float>() != 0.0f) {
                field.value_.set(0.0f);
                return true;
            }
            return changed;
        });
        r.object_drawer<Timer>([](editor::UILayout& ui, vulcal::reflect::ValueRef object) {
            ui.prop(object, "state");
            if (object.get<Timer>().state_ == State::Running) ui.prop(object, "seconds");
        });
    }
};

void customize_timer(editor::EditorLayer& layer) {
    layer.registry().add_plugin<TimerDrawers>();
}
```

`ui.default_properties(object)` 跳过对象 Drawer，仍为每个可见属性查找字段 Drawer。`ui.prop(object, "seconds", vulcal::reflect::Range{ 0, 60 })` 可为本次绘制覆盖范围。`field.draw_default()` 只画默认控件，不会再次调用字段 Drawer。布局负责标签、控件 ID 和变更汇总。禁用作用域传给 Drawer 的借用值也只读。不要跨帧保存 `PropertyField`、`UILayout` 或 `ValueRef`。

字段 Drawer 只在实际修改后返回 `true`。对象 Drawer 不需要返回值，Inspector 根据 `ui.changed()` 提交组件并更新 `scene_revision`。可拷贝构造且可移动赋值的组件在副本上编辑，未报告修改时丢弃副本。其余组件就地编辑，不报告修改不会撤销写入。复制实体和进入 Play 使用组件的 C++ 拷贝构造函数。若要复制的实例不可拷贝，操作会报出组件键并失败，不会静默丢弃组件。

## 接入 Lua

上面的 `Timer` 已经可以直接在 Lua 中使用，不需要为组件编写 sol2 绑定。`entity:get_component` 使用场景键 `timer`，不是类型 ID `game.timer`，属性和枚举也使用注册名：

```lua
local timer

function on_create()
    timer = entity:get_component("timer") or entity:add_component("timer")
    timer.state = "running"
end

function on_update(dt)
    if timer.state == "running" then
        timer.seconds = timer.seconds + dt
    end
end
```

### 访问权限

| 标记 | 放置位置 | Lua 权限 |
| --- | --- | --- |
| 不标记 | 属性 | 不可读写，即使 Inspector 可编辑、YAML 可保存 |
| `Script{}` | 属性 | 允许读写，但不能覆盖 `const` 或 `ReadOnly{}` |
| `Script{ .read_only_ = true }` | 属性 | 仅对脚本只读，不影响编辑器或 YAML 写回 |
| `.attribute(ScriptAttachable{})` | 组件类型 | 允许脚本添加和移除该组件，不额外开放任何字段 |

如果只允许脚本操作编辑器已放置的计时器，移除 `ScriptAttachable`，并把 `on_create` 中的第一行改为 `timer = assert(entity:get_component("timer"))`。`Hidden`、`Transient` 不参与脚本授权；`Range` 不会自动限制脚本写入的数值。

- `entity:get_component(key)` 返回组件代理；实体已失效、组件不存在或没有开放任何字段和增删权限时返回 `nil`。`entity:has_component(key)` 遵循相同规则。`scene:find`、`scene:find_by_id`、`scene:entities` 和 `scene:create_entity` 返回的实体均使用当前脚本的注册表。
- `entity:add_component(key)` 默认构造并返回代理，重复添加会报错。`entity:remove_component(key)` 返回是否实际移除。两者均要求显式授权。内置 Transform、Environment 不允许脚本增删；Script 组件不对 Lua 开放。
- 代理指向**实体上的组件槽位**，可以跨帧保存。每次访问都重新查找实例，不保存 ECS 地址。组件被移除后，访问会报错；若在同一实体上重新添加同类组件，代理指向新实例。实体销毁后，即使底层索引被其他实体复用，原代理也不会指向它。
- 字段名拼错、访问未授权字段、类型不匹配等情况会抛出带类型 ID 和字段名的 Lua 错误，例如 `game.timer.seconds: Expected a number`。可用 `pcall` 捕获。未捕获的回调错误由 `ScriptRuntime` 记录并停用对应脚本实例。

### 值的表示

- `bool`、`std::string`、浮点数分别对应布尔值、字符串和数值。浮点写入必须有限且不溢出；整数必须能无损转换到目标整数类型。超出 Lua 有符号整数上限的 `uint64_t` 读为十进制字符串，写入 `uint64_t` 时也接受十进制字符串。
- `glm::vec2/3/4` 读为从 1 开始的数组副本，需要整字段赋值才能写回，例如 `local v = transform.translation; v[1] = 2; transform.translation = v`。带 `Color{}` 的四维向量也接受三个分量，透明度补为 1。
- 枚举使用 `.value(...)` 中的名称，不接受底层整数或未注册名称。纹理、网格、材质 ID 用十进制字符串表示，内置组件的资源 ID 对脚本只读。
- `entity.sprite`、`entity.camera`、`scene.environment` 等快捷入口使用同一套组件代理。`camera.fov` 使用角度，`camera.perspective_fov_y` 使用弧度，`camera.near` / `camera.far` 对应当前投影模式的裁剪面。

### 编辑器和独立运行

编辑器 Play 使用 `layer.session().schema()` 和运行时场景副本。独立 Player 在 `app.push_layer(...)` 前调用 `register_timer(player_layer->schema())`，让场景加载和脚本使用同一份配置。自行使用运行时时，构造 `vulcal::script::ScriptRuntime runtime(schema)`；省略参数时只使用内置配置。注册表必须比运行时存活得更久，启动脚本前完成注册。

`.vpak` 包含场景数据和 Lua 文件，不包含 C++ 类型实现。自定义组件的注册函数需要编译进使用它的编辑器和 Player，不能仅靠场景文件或脚本动态定义新的 C++ 类型。

### 内置场景格式

`scene/scene_schema.cpp` 定义 `transform`、`mesh_renderer`、`sprite_renderer`、`camera`、`light`、`environment` 和 `script` 七种组件。它们共用同一套属性读写逻辑。`SceneSerializer` 负责格式版本、实体 ID、名称和组件遍历。`transform` 由 `create_entity` 创建，文件中必须存在，其他组件按需创建。

场景格式仍为版本 1。旧灯光没有 `range` 时保留默认值；未知灯光类型和摄像机投影名分别回退到 `directional` 和 `orthographic`。`Range` 等编辑器提示不会限制文件中的数值。若新增字段需要允许旧文件缺省，请设置合理的成员初始值并标记 `OptionalField{}`。

## 验证

从仓库根目录运行测试（已配置 `linux-debug`，`editor_panel_test` 需要 `BUILD_APPS=ON`）：

```sh
cmake --build --preset linux-debug --target reflection_test ecs_test editor_state_test editor_panel_test
ctest --test-dir build/linux-debug -R '^Reflection|^ScriptRuntime\.|^SceneSerializer\.|^EditorSession\.|^EditorPanels\.' --output-on-failure
```
