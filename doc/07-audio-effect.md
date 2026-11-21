# 07 · 音频效果面

> 音频和 HDR 同类：**结果论**。用户只能听，不能“操作音频管线”。
> 三个平台各用各的 API，不做统一，也不需要用户感知。

## 1. 原则

| 原则 | 说明 |
|---|---|
| A1 | 音频输出完全交给 mpv 的 `ao`，不自研 |
| A2 | **音频是主时钟**，视频跟随音频（mpv 内部已实现） |
| A3 | UI 只暴露“音量 / 静音 / 设备选择”，不暴露采样率、缓冲、独占模式 |
| A4 | 设备切换、路由变化由后端自动处理，失败才上报 `Warning` |
| A5 | 音量曲线使用 mpv 的感知曲线，不自研 dB 映射 |

## 2. 平台后端

| | Windows | Linux | Android |
|---|---|---|---|
| 首选 `ao` | `wasapi` | `pipewire` | `aaudio` |
| 备选 | `sdl3`（兜底） | `pulse` → `alsa` | `audiotrack` → `opensles` |
| 共享模式 | ✅ 默认 | ✅ | ✅ |
| 独占/直通 | ✅ WASAPI exclusive（可选） | ✅ ALSA hw | ❌ |
| 设备枚举 | `--audio-device=help` | 同 | `AudioManager`（平台适配） |
| 路由变化 | `IMMNotificationClient`（mpv 内部） | PipeWire registry | `AudioDeviceCallback`（平台适配） |

mpv 配置：

```
ao=wasapi,pipewire,pulse,alsa,aaudio,audiotrack,opensles,sdl3   # 按序尝试
audio-fallback-to-null=yes
audio-client-name=cpAnyPlayer
```

## 3. 音量

| 项 | 规则 |
|---|---|
| 范围 | 0–100（mpv `volume`） |
| 步进 | 键盘/手柄 5%，滚轮 5% |
| 曲线上限 | 100%（不做软件增益 >100%） |
| 静音 | `mute` 属性，保留原音量值 |
| 系统混音 | 不做额外衰减，尊重系统音量 |

**禁止**在应用内做归一化（ReplayGain 作为可选设置，v1.0）。

## 4. 音频直通（SPDIF / HDMI）

| 项 | 说明 |
|---|---|
| 开关 | 设置页“音频直通”，默认关 |
| 参数 | `--audio-spdif=ac3,eac3,dts,dts-hd,truehd` |
| 生效条件 | 设备支持 + 用户开启；否则自动解码为 PCM |
| 失败表现 | 无声音 → 自动关闭直通并提示（`Warning`） |
| UI | 只显示“直通：开/关/不可用” |

## 5. 音频焦点与打断（Android / Windows）

| 平台 | 机制 | 映射 |
|---|---|---|
| Android | `AudioFocusRequest` | 失去焦点 → `pause`；短暂打断（通知音）→ `duck` |
| Windows | WASAPI 会话事件 | 其他应用通话时由系统 duck，应用不处理 |
| Linux | 无统一机制 | 不处理 |

**实现位置**：`src/platform/android/`（平台代码），只调用 `PlayerService::pause()`，不直接操作 UI。

## 6. 音画同步

| 项 | 规则 |
|---|---|
| 主时钟 | 音频设备时钟（mpv 内部） |
| 视频落后 | 丢帧（mpv `--framedrop=vo`） |
| 视频超前 | 等待 vsync |
| 用户微调 | 设置页“音频延迟” ±500ms（`--audio-delay`），v1.0 |
| 变速 | mpv `speed`，音频做时间伸缩（`--audio-pitch-correction=yes`） |

## 7. 设备选择

```
设置 → 音频 → 输出设备
  ├─ 自动（跟随系统默认）
  ├─ 扬声器
  ├─ HDMI
  └─ 蓝牙
```

- 列表来自 `mpv_get_property("audio-device-list")`；
- 选择后 `mpv_set_property_string("audio-device", id)`；
- 失败回退“自动”并提示；
- **不显示采样率/位深**（用户不可感知，且不同平台差异大）。

## 8. 状态回显（EffectStatus 的一部分）

| 字段 | 来源 | UI |
|---|---|---|
| `volume` | mpv `volume` | 滑块 |
| `muted` | mpv `mute` | 图标 |
| `audioDevice` | mpv `audio-device` | 设置页文本 |
| `audioCodec` | mpv `audio-codec-name` | 详情页（只读） |
| `passthrough` | 应用设置 | 开关 |
| `error` | `ao` 初始化失败 | Toast |

## 9. 已知风险

| 风险 | 缓解 |
|---|---|
| Windows 独占模式下切歌卡顿 | 默认共享模式，独占只作为高级选项 |
| 蓝牙设备延迟大 | 提供“音频延迟”微调（v1.0） |
| Android 音频焦点处理依赖 Activity 生命周期 | 平台适配器统一管理，UI 不感知 |
| PipeWire 在部分发行版未安装 | 自动回退 `pulse` → `alsa` |
| 直通时字幕/UI 音效无声 | UI 音效禁用（本来也不用） |
