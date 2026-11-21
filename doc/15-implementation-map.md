# 15 · 文档到代码的映射

> 用于评审：每一条契约都能在代码里找到对应实现；找不到的即为未完成项。

## 1. 契约映射

| 文档 | 契约 | 代码 | 状态 |
|---|---|---|---|
| [02](02-interaction-model.md) §2 | `InputEvent` | `src/input/include/cpap/input/input_event.h` | ✅ |
| [02](02-interaction-model.md) §2.1 | `DeviceProfile` | 同上 | ✅ |
| [02](02-interaction-model.md) §3 | 手势阈值 | `src/input/include/cpap/input/gesture_recognizer.h` | ✅ |
| [03](03-input-adapters.md) §2 | Qt 适配 | `src/input/src/input_router.cpp` | ✅ |
| [03](03-input-adapters.md) §3.2 | SDL3 手柄 | `src/input/sdl3/` | ✅（已验证编译与启动） |
| [03](03-input-adapters.md) §3.3 | Android 手柄 | 计划 `src/input/android/` | ⏳ v0.2 |
| [04](04-text-input.md) §3 | 文本框包装 | `src/ui/qml/components/CpapTextField.qml` | ✅ |
| [05](05-actions-and-bindings.md) §2 | `ActionId` | `src/input/include/cpap/input/action.h` | ✅ |
| [05](05-actions-and-bindings.md) §3 | 上下文栈 | `src/input/src/context_stack.cpp` | ✅ |
| [05](05-actions-and-bindings.md) §5 | 默认绑定 | `src/input/src/default_bindings.cpp` | ✅ |
| [05](05-actions-and-bindings.md) §7 | 派发 | `src/input/src/action_map.cpp` | ✅ |
| [06](06-video-effect.md) §2 | `IVideoPresenter` | `src/player/include/cpap/player/video_presenter.h` | ✅ |
| [06](06-video-effect.md) §3 | FBO 渲染 | `src/backend/mpv/src/mpv_video_item.cpp` | ✅ |
| [06](06-video-effect.md) §4 | HDR 直通 | `MpvNativeWindowPresenter` | ⏳ v1.0 |
| [07](07-audio-effect.md) | 音频后端 | libmpv `ao` | ✅（库内） |
| [08](08-state-contract.md) §2 | `PlayerStatus` | `src/core/include/cpap/core/player_status.h` | ✅ |
| [08](08-state-contract.md) §3 | `IPlayerBackend` | `src/core/include/cpap/core/player_backend.h` | ✅ |
| [08](08-state-contract.md) §4 | `PlayerService` | `src/player/src/player_service.cpp` | ✅ |
| [09](09-ui-spec.md) §3 | 设计令牌 | `src/ui/qml/theme/MpcTheme.js` | ✅ |
| [09](09-ui-spec.md) §4 | 组件 | `src/ui/qml/components/Mpc*.qml` | ✅ |
| [09](09-ui-spec.md) §6 | 选项窗口 | `src/ui/qml/dialogs/OptionsDialog.qml` | ✅ |
| [09](09-ui-spec.md) §12 | 动效 | 0ms / Toast 120ms | ✅（减少动效 v0.2） |
| [10](10-build-release.md) | 构建 | `CMakeLists.txt`、`scripts/` | ✅ |

## 2. 自动化检查映射

| 文档要求 | 实现 | 位置 |
|---|---|---|
| 业务代码无平台判断 | `scripts/check-no-platform.ps1` | 已通过 |
| 输入契约单测 | `tests/test_input.cpp` | 12 组用例 |
| QML 语法 | `qmllint`（`.qmllint.ini`） | 0 error |
| 状态去重 | `PlayerService::pushStatus` | 位置节流 100ms |

## 3. 已知未实现（与文档一致）

| 项 | 文档位置 | 计划 |
|---|---|---|
| HDR 直通 | [06](06-video-effect.md) §4、ADR-007 | v1.0 |
| Android 手柄适配 | [03](03-input-adapters.md) §3.3 | v0.2 |
| 触摸拖动 seek / 亮度手势 | [09](09-ui-spec.md) §6 | v0.2 |
| 减少动效 | [09](09-ui-spec.md) §12 | v0.2 |
| 空间导航（手柄方向键按几何最近） | [02](02-interaction-model.md) §4.3 | v1.0 |
| 重绑定 UI | [05](05-actions-and-bindings.md) §8 | v0.2 |
| 录制回放 runner | [11](11-testing.md) §3 | v0.2（格式已定义） |
| 单实例 | [00](00-scope.md) §4 | v0.2 |
