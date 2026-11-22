# 13 · 设计评审报告

> 评审对象：本目录 00–12 全部文档。
> 评审目标：**找出互相冲突、无法实现、或违反核心约束的设计**。
> 结论：发现 **14 处** 需要修正的问题（P0/P1/P2），已全部在文档中修正。另有 4 项遗留风险，不阻塞 v0.1。

## 1. 评审结论摘要

| 级别 | 数量 | 含义 |
|---|---|---|
| P0（互相矛盾） | 4 | 两份文档对同一件事定义不同，照做会出错 |
| P1（无法实现/违反约束） | 4 | 设计在当前技术条件下做不出来，或破坏“业务无平台” |
| P2（不精确/命名不一致） | 6 | 不影响架构，但会导致实现分歧 |
| 遗留风险 | 4 | 已知限制，记录并接受 |

---

## 2. P0 · 互相矛盾

### R-01 `IVideoPresenter` 的位置违反“core 无 Qt”

| 项 | 内容 |
|---|---|
| 冲突 | [01 §4](01-architecture.md) 把 `video_presenter.h` 放在 `src/core/include/cpap/core/`；[06 §2](06-video-effect.md) 的接口签名使用 `QQuickItem*` |
| 后果 | `cpap_core` 被迫依赖 Qt，破坏 ADR-011 与“核心可独立测试” |
| 修正 | 接口移至 `src/player/include/cpap/player/video_presenter.h`；`core` 只保留纯数据与 `IPlayerBackend`。已修改 01 §4 |

### R-02 长按既是“合成 Secondary”又是“独立 Trigger”

| 项 | 内容 |
|---|---|
| 冲突 | [02 §3](02-interaction-model.md)：`LongPress` → 合成 `Secondary`；[05 §5.2](05-actions-and-bindings.md)：同时绑定 `Secondary` 与 `LongPress` 到 `UiContextMenu` |
| 后果 | 长按可能派发两次上下文菜单 |
| 修正 | `LongPress` **只作为合成器**，不进入 ActionMap。ActionMap 只认 `Secondary`。已删除 05 中的 `LongPress` 绑定行，并在 02 §3 注明 |

### R-03 平台合成的 press-and-hold 与自定义长按重复触发

| 项 | 内容 |
|---|---|
| 冲突 | [02 §3.1](02-interaction-model.md) 要求“关闭 Windows 系统合成”，但关闭需要原生事件过滤器，属于平台代码，违反 [00 C2](00-scope.md)；[03 §2.6](03-input-adapters.md) 又说“若不可行则去重” |
| 后果 | 要么违反约束，要么双触发 |
| 修正 | **v0.1 不关闭系统合成**，改为在 `GestureRecognizer` 内做 **250ms 同位置 Secondary 去重**（与平台无关）。`SetGestureConfig` 移到 v1.0 的 `src/platform/windows` 优化项。已修改 02 §3.1、03 §2.6 |

### R-04 控制条可见/不可见被当成“状态”，但键位表按“上下文”写

| 项 | 内容 |
|---|---|
| 冲突 | [05 §3](05-actions-and-bindings.md) 的上下文只有 `Global/Player/Dialog/TextInput`；[05 §6](05-actions-and-bindings.md) 又要求 `Gamepad South` 在控制条可见时为 `UiConfirm`、隐藏时为 `PlaybackToggle` |
| 后果 | 无法用现有 ContextStack 表达，实现时会临时加判断，破坏结构 |
| 修正 | 把 `PlayerControlsVisible` / `PlayerControlsHidden` 正式定义为 `Player` 的两个子上下文，由 `PlayerScreen` 压栈；并同步 Dpad 行为差异。已修改 05 §3 与 §5.2 |

---

## 3. P1 · 无法实现或违反约束

### R-05 验收项 G8 要求“两个 Presenter 实现”，但 v0.1 只做一个

| 项 | 内容 |
|---|---|
| 冲突 | [00 §3 G8](00-scope.md)：`IVideoPresenter` 有两个实现；[06 §2](06-video-effect.md)：v0.1 只实现 `MpvFboPresenter` |
| 后果 | 验收项无法达成 |
| 修正 | G8 改为“接口存在，且有 `MpvFboPresenter` 与 `NullPresenter` 两个实现（后者用于测试与无后端启动）”。已修改 00 §3 |

### R-06 Linux 的“原生窗口 Presenter”实际不可行

| 项 | 内容 |
|---|---|
| 冲突 | [06 §4.2](06-video-effect.md) 表格写 Linux 用 Wayland subsurface；但 mpv 不支持嵌入外部 Wayland 表面（`--wid` 在 Wayland 无效） |
| 后果 | 该格无法实现 |
| 修正 | Linux 列改为：**v1.0 不支持 HDR 直通**，继续使用 FBO 路径；Wayland 自建表面属于 v2 讨论。已修改 06 §4.2 与 §9 |

### R-07 输入层被要求“关闭系统手势”，属于平台代码

| 项 | 内容 |
|---|---|
| 冲突 | 同 R-03。此外 [03 §5](03-input-adapters.md) 声称“平台差异收敛在适配器”，但关闭系统手势没有被列进任何适配器 |
| 后果 | 实现时无处安放 |
| 修正 | 与 R-03 合并处理；03 §5 增加一行“系统手势拦截（v1.0，`src/platform/windows`）” |

### R-08 单手手柄导航与 Dpad 快进冲突

| 项 | 内容 |
|---|---|
| 冲突 | [02 §4.3](02-interaction-model.md)：手柄方向键用于导航；[05 §5.2](05-actions-and-bindings.md)：Dpad 左右用于 seek |
| 后果 | 同一按键两个含义，取决于焦点位置，行为不可预测 |
| 修正 | 用 R-04 的子上下文解决：`PlayerControlsHidden` 时 Dpad 左右 = seek；`PlayerControlsVisible` 时 = 焦点导航。已写入 05 §5.2 |

---

## 4. P2 · 不精确或命名不一致

### R-09 未定义的动作名

| 项 | 内容 |
|---|---|
| 冲突 | [05 §5.2](05-actions-and-bindings.md) 使用 `PlaybackSeekFwd` / `PlaybackSeekBack`，动作清单中不存在 |
| 修正 | 改为 `PlaybackSeekFwdSmall` / `PlaybackSeekBackSmall`。已修改 |

### R-10 `UIActionBus` / `ActionBus` 命名不一致

| 项 | 内容 |
|---|---|
| 冲突 | [01 §3.3](01-architecture.md) 写 `UIActionBus`；[05 §7](05-actions-and-bindings.md) 写 `bus` |
| 修正 | 统一为 `ActionBus`。已修改 01 与 05 |

### R-11 事件消费顺序未定义（控件本地处理 vs ActionMap）

| 项 | 内容 |
|---|---|
| 冲突 | [05](05-actions-and-bindings.md) 假设所有输入都进 ActionMap；但 QML 控件（按钮、进度条）会自己消费事件 |
| 后果 | 同一按键可能既操作控件又触发全局动作 |
| 修正 | 在 05 §3 增加规则 0：**QML 控件本地处理器优先；未被消费的事件才进入 ActionMap**。已修改 |

### R-12 引用了不存在的 Qt API

| 项 | 内容 |
|---|---|
| 冲突 | [09 §9](09-ui-spec.md) 要求读取 `QStyleHints::reduceMotion()`；Qt 6.8 的 `QStyleHints` 没有该接口 |
| 后果 | 按文档实现无法编译 |
| 修正 | v0.1 将 `AppController::reduceMotion` 固定为 `false`，v0.2 由平台适配器上报；UI 规格中已移除该要求 |

### R-13 验收项 G4 要求“可重绑定”，但重绑定 UI 是 v0.2

| 项 | 内容 |
|---|---|
| 冲突 | [00 §3 G4](00-scope.md) 要求 v0.1 可重绑定；[05 §8](05-actions-and-bindings.md) 把重绑定列为 v0.2 |
| 后果 | v0.1 无法验收 |
| 修正 | G4 改为“快捷键全量可用；重绑定 UI 属 v0.2”。已修改 00 §3 |

### R-14 手柄验收项在默认构建下不可达

| 项 | 内容 |
|---|---|
| 冲突 | [00 §3 G5](00-scope.md) 要求手柄操作全部功能；`CPAP_WITH_SDL3` 默认 `OFF` |
| 后果 | 默认构建验收失败 |
| 修正 | G5 注明需要 `-DCPAP_WITH_SDL3=ON`（发布构建开启）；测试矩阵同步标注。已修改 00 §3、11 §4.1 |

---

## 5. 其他已同步的小修正

| 位置 | 修正 |
|---|---|
| [00 C2](00-scope.md) | 平台代码范围补充 `src/platform/**`、`src/input/sdl3`、`src/input/android` |
| [01 §6](01-architecture.md) | SDL3 由“自建事件线程”改为“主线程定时器轮询”，与 03 一致 |
| [02 §5](02-interaction-model.md) | 明确 Touch 按下态为“涟漪 + 高亮”，避免与 09 的 Pressed 描述冲突 |
| [09 §4](09-ui-spec.md) | `CpapButton` 的次级点击改为“Secondary（含长按合成）”，与 02/05 对齐 |
| [09 §6](09-ui-spec.md) | 手势表增加“版本”列：双击/右键/滚轮为 v0.1，拖动类为 v0.2，捏合为 v1.0 |
| [10 §9](10-build-release.md) | 平台检查脚本改为按目录白名单实现（原 `-Exclude` 写法不适用于路径） |
| [10 §4](10-build-release.md) | 脚本要求 PowerShell 7（`pwsh`），Windows PowerShell 5.1 不支持脚本中的 7.0 语法 |

---

## 6. 遗留风险（接受，不阻塞 v0.1）

| ID | 风险 | 影响 | 缓解 | 复核时间 |
|---|---|---|---|---|
| K-01 | Qt 不提供触摸历史采样点 | 快速滑动的手势识别精度略低 | 手势层插值；阈值放宽到 8dp | v0.2 |
| K-02 | v0.1 无 HDR 直通 | HDR 内容被 tone map 到 SDR | 明确写入非目标；v1.0 提供 `NativeWindowPresenter` | v1.0 |
| K-03 | Windows HDR 与 UI 叠加不可兼得 | 桌面控件需放在视频区域外 | 产品接受；或 v2 走单交换链自合成 | v1.0 |
| K-04 | 强制 OpenGL RHI 可能在某些驱动上回退软件渲染 | 性能骤降 | 启动自检 + 提示；必要时允许 `--gpu-api=d3d11` 的实验开关 | v0.2 |

---

## 7. 一致性复核清单（每次改契约文档重跑）

- [ ] 所有 `ActionId` 在 05 与代码枚举中一致
- [ ] 所有 `InputEvent` 字段在 02 与 `input_event.h` 中一致
- [ ] `PlayerStatus` 字段在 08 与 `player_status.h` 中一致
- [ ] 没有文档声称“v0.1 有 HDR 直通”
- [ ] 没有文档要求业务代码做平台判断
- [ ] 没有动作被绑定到两个不同 Trigger 且语义冲突
- [ ] 每个“必须”都有对应的验收项
- [ ] 被否方案没有被其他文档重新引入

---

## 8. 实现阶段的后续变更

评审完成后，实现阶段对以下决策做了升级（不是评审遗漏，而是需求变化）：

| 变更 | 说明 | 文档 |
|---|---|---|
| HDR 提前到 v0.1 | Windows 改为原生窗口 + D3D11，实测 HDR10 直通 | ADR-013、[06](06-video-effect.md) |
| UI 改为现代深色 | 无菜单栏/状态栏、图标工具栏、右侧面板 | ADR-014、[09](09-ui-spec.md) |
| 画面滤镜 | libplacebo 参数映射 + 设置页 | ADR-015、[06](06-video-effect.md) §5 |
| 无系统窗口外壳 + 高分屏 | 自绘标题栏、PerMonitorV2、分数缩放、原生视频子窗口 DPR 换算 | ADR-016、[09](09-ui-spec.md) §1.1–1.2 |
| 组件级输入作用域 | 窗口级派发改为 `InputScope`；左键不再被全局消费，右键菜单只在视频区 | ADR-017/018、[02](02-interaction-model.md) §2.3 |
| Android 首版 | NullPlayer APK 验证交互面；平台差异收敛为能力属性；窄屏布局降级 | ADR-019、[16](16-android.md) |
| Android 视频输出 | libmpv render API + GLES FBO；FBO 按物理像素；预编译 libc++ 替换 | ADR-020、[16](16-android.md) §3–4 |
| Vulkan 后端 | Windows `winvk` 已验证 HDR10 直通；Android 需自建 libmpv + SurfaceView | ADR-021、[06](06-video-effect.md) §4.1 |
| 实测记录 | `video-out-params = pq\|bt.2020`、`outHdr hdr10` | [15](15-implementation-map.md) §3 |

原 R-02（长按双触发）进一步修正：**鼠标长按不再合成右键**，只有触摸/笔长按才合成
（单元测试 `testMouseLongPressDoesNotOpenMenu`），从根本上避免“左键按住弹出菜单”。
