# 14 · 术语表

## 架构

| 术语 | 定义 |
|---|---|
| **交互面** | 用户能表达意图的部分：输入、文本、焦点、反馈。必须跨平台一致 |
| **效果面** | 用户只能接受结果的部分：解码、渲染、音频、HDR。允许分叉 |
| **Intent / Action** | 用户意图的抽象（如 `PlaybackToggle`），与物理输入解耦 |
| **Binding / Trigger** | 把物理输入（Trigger）映射到意图（Action）的关系 |
| **Context Stack** | 动作匹配的优先级栈：`TextInput` > `Dialog` > `Player` > `Global` |
| **DeviceClass** | 设备类别：Keyboard / Mouse / Touch / Pen / Gamepad |
| **DeviceProfile** | 运行时设备能力：是否有键盘、触摸、手柄、最大触摸点、保留键 |
| **Normalized Input** | 归一化事件 `InputEvent`，不含平台字段 |
| **InputRouter** | 把 `InputEvent` 分发给手势识别与 ActionMap 的组件 |
| **PlayerService** | Qt 门面，把命令转给后端、把状态转成信号 |
| **IPlayerBackend** | 播放后端契约（纯 C++，无 Qt） |
| **IVideoPresenter** | 视频呈现契约（Qt 层），有 FBO 与原生窗口两种实现 |
| **EffectCommands / EffectStatus** | 交互面 ↔ 效果面的命令与只读状态 |

## 输入

| 术语 | 定义 |
|---|---|
| **逻辑键 / 物理键** | 逻辑键随布局变化（`Q` 在 AZERTY 是 `A`）；物理键是扫描码位置 |
| **AltGr** | 欧洲布局的第三层修饰键；Windows 上是 `Ctrl+Alt`，X11 上是 `GroupSwitch` |
| **Preedit / Composition** | IME 尚未提交的组合串（如拼音 `nihao`） |
| **Commit** | IME 提交最终文本 |
| **候选窗** | IME 显示候选词的浮窗，需跟随光标 |
| **LongPress** | 按住 ≥ 500ms 且位移 ≤ 8dp，统一合成为 `Secondary` |
| **FocusVisible** | 仅当最后由键盘/手柄操作时显示焦点环 |

## 视频

| 术语 | 定义 |
|---|---|
| **render API** | libmpv 提供的嵌入渲染接口（`mpv_render_context`），可渲染进外部 GL FBO |
| **FBO** | OpenGL 帧缓冲对象；Qt 场景图用它承载自定义渲染 |
| **`wid`** | mpv 的窗口嵌入参数，让 mpv 在指定的原生窗口里自建交换链 |
| **Presenter** | 视频呈现方式的抽象：FBO（SDR，可叠加 UI）/ 原生窗口（HDR，桌面不可叠加） |
| **hwdec** | 硬件解码（D3D11VA / VA-API / MediaCodec） |
| **零拷贝** | 解码输出直接作为 GPU 纹理使用，不经过 CPU 内存 |
| **Swapchain** | 交换链，GPU 呈现到屏幕的缓冲队列 |
| **Tone mapping** | 把 HDR 亮度范围映射到 SDR 显示能力的算法（BT.2390 / spline） |
| **PQ (ST 2084)** | HDR 传输函数，HDR10/杜比视界的基准 |
| **HLG** | 广播用 HDR 传输函数 |
| **BT.2020** | HDR 广色域标准 |
| **HDR10** | 10bit PQ + BT.2020 + 静态元数据（MaxCLL/MaxFALL） |
| **HDR10+** | 动态元数据（ST 2094-40） |
| **Dolby Vision** | 杜比动态 HDR，解码需授权，播放器只能直通 |
| **直通（Passthrough）** | 像素与元数据原样送到显示器，中间不做 tone mapping |
| **参考白（203 nits）** | BT.2408 规定的 SDR 图形白点在 HDR 中的亮度 |

## 音频

| 术语 | 定义 |
|---|---|
| **ao** | mpv 的音频输出模块（wasapi/pipewire/aaudio…） |
| **主时钟** | A/V 同步的基准，本项目为音频设备时钟 |
| **直通（SPDIF）** | 把 AC3/DTS 码流原样送给功放解码 |
| **Duck** | 被其他应用打断时临时降低音量 |

## 平台

| 术语 | 定义 |
|---|---|
| **SurfaceView** | Android 的独立绘制表面，可被硬件合成器（HWC）作为独立图层 |
| **Subsurface** | Wayland 的子表面，默认位于父表面之下 |
| **DComp** | Windows DirectComposition，可视化树合成 |
| **MPO** | Windows 多平面叠加（Multi-Plane Overlay），由显示控制器直接合成视频层 |
| **WASAPI** | Windows 音频会话 API |
| **PipeWire / PulseAudio / ALSA** | Linux 音频栈的三层 |
| **AAudio / Oboe** | Android 低延迟音频 API |
| **系统保留键** | 应用无法接收的键：Android Home/Recents、Windows Ctrl+Alt+Del |

## 项目

| 术语 | 定义 |
|---|---|
| **P0/P1** | 缺陷级别；一致性破坏一律 P1 |
| **NullPlayer** | 无 libmpv 时的演示后端，用于开发与 CI |
| **录制回放** | 把归一化输入与期望意图存成 JSONL，在 CI 中重放 |
