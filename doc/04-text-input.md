# 04 · 文本输入与 IME

> **一句话：不自己实现文本编辑。** 所有文本输入都使用 Qt Quick 的 `TextInput` / `TextField` / `TextArea`，IME 由 Qt 平台插件负责。

## 1. 为什么

| 自己实现 | 后果 |
|---|---|
| 用 `Keys.onPressed` 拼字符串 | 中文/日文/韩文输入法完全不可用 |
| 自己画候选窗 | 需要分别接 IMM32/TSF、IMContext、InputConnection |
| 自己维护光标/选区 | 与 IME 的组合串、`deleteSurroundingText` 冲突 |
| 用非框架控件（ImGui/SDL 自绘） | 无候选窗定位、无 `deleteSurroundingText` → 直接出局 |

这些正好是 [00-scope](00-scope.md) 里“最具价值”的部分，必须由框架承担。

## 2. Qt 提供的保证

| 能力 | Qt 机制 | 状态 |
|---|---|---|
| 组合串（composition） | `QInputMethodEvent::preeditString()` | ✅ |
| 候选窗跟随光标 | `QQuickItem::inputMethodQuery(ImCursorRectangle)` | ✅ |
| 提交文本 | `commitString()` | ✅ |
| 删除周围文本 | `QInputMethodEvent::replacementStart/Length` | ✅ |
| 全屏编辑（横屏） | Android `InputConnection` extract mode | ✅（Android 平台插件） |
| 密码框 | `echoMode: TextInput.Password` | ✅ |
| 硬件+软键盘混用 | `QInputMethod::commit` | ✅ |
| 撤销/重做 | `TextInput` 内置 | ✅（Qt 6.x） |

## 3. 组件契约

UI 层统一使用包装组件，禁止直接使用裸 `TextInput`：

```qml
// src/ui/qml/components/CpapTextField.qml
CpapTextField {
    id: urlField
    placeholder: qsTr("输入地址或搜索")
    text: ""                       // 与业务模型的单向/双向绑定
    onAccepted: controller.openUrl(text)
    onEditingFinished: inputContext.pop()   // 编辑结束，恢复快捷键
}
```

```qml
// 包装组件内部（示意）
TextField {
    id: inner
    focus: true
    onActiveFocusChanged: activeFocus ? inputContext.push("text") : inputContext.pop()
    Keys.onEscapePressed: { inner.focus = false; event.accepted = true }
    Keys.onReturnPressed:  { accepted(); event.accepted = true }
}
```

**包装组件负责：**
1. 进入/退出时压栈/弹栈 `TextInput` 上下文；
2. 屏蔽 `Tap` 以外的全局快捷键（见 [05](05-actions-and-bindings.md) §3.2）；
3. 统一的错误态、字数限制、清空按钮；
4. IME 组合期间不触发 `onTextChanged` 的业务逻辑（只在 `commit` 后触发）。

## 4. 快捷键抑制

编辑状态必须独占键盘，否则中文输入时按空格会触发播放/暂停。

| 上下文 | 行为 |
|---|---|
| `ContextStack` 顶层为 `TextInput` | 除 `Esc` / `Enter` / `Tab` 外，所有快捷键**不匹配** |
| 退出编辑 | 弹栈，恢复正常匹配 |

实现：`ActionMap::dispatch` 先问 `ContextStack::top()`；若其 `swallowKeys == true`，只放行白名单。

## 5. 焦点与候选窗

| 要求 | 实现 |
|---|---|
| 光标矩形上报 | Qt 自动 `inputMethodQuery`；自定义 Item 必须实现 `ImCursorRectangle` |
| 窗口内滚动 | `TextField` 必须放在 `Flickable` 中，Qt 自动滚动到可见 |
| 候选窗不出屏 | 由 Qt 平台插件负责；Android 上由窗口 `adjustResize` 处理 |
| 全屏时编辑 | 使用 `TextField` 的默认行为，不自己实现浮层 |

## 6. 验收清单（12 条，逐条手动跑）

| # | 场景 | 期望 |
|---|---|---|
| 1 | 中文拼音 `nihao` | 显示带下划线组合串，候选窗跟随光标 |
| 2 | 中文选词 | 正确 commit，业务只收到一次变更 |
| 3 | 日文转换中按空格 | **不**触发播放/暂停 |
| 4 | 韩文组合/分解 | 正确 |
| 5 | 死键 `´` + `e` | 输出 `é` |
| 6 | 德语 AltGr+Q | 输出 `@` |
| 7 | 长按退格 | 连续删除，不卡顿 |
| 8 | 选区替换 | 替换选中文本 |
| 9 | 拼音输错整段回退 | `deleteSurroundingText` 正确 |
| 10 | 密码框 | 不弹候选、不记录 |
| 11 | 硬件键盘 + 软键盘混用 | 不重复提交 |
| 12 | 编辑中点击视频画面 | 焦点正确转移，组合串被提交或取消 |

**任何一条不通过，视为框架选型失败，必须换框架而不是打补丁。**

## 7. 已知风险

| 风险 | 影响 | 缓解 |
|---|---|---|
| Windows IME 候选窗在 DPI 缩放下的位置偏差 | 低 | Qt 6.8 已修复大部分；实测 |
| Wayland 下 `text-input-v3` 支持度不一 | 中 | 记录为 Linux 已知问题；必要时用 `QT_IM_MODULE` 回退 |
| Android 全屏编辑模式样式不可定制 | 低 | 接受系统样式 |
| 自定义 `QQuickItem` 未实现 `inputMethodQuery` | 高（候选窗跑到左上角） | 代码评审检查 |
