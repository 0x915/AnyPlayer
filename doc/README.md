# cpAnyPlayer 设计文档

> 一个跨 Windows / Android / Linux 的视频播放器。
> 核心命题：**交互面必须一致，效果面允许分叉。**

## 阅读顺序

| # | 文档 | 内容 | 主要读者 |
|---|---|---|---|
| 00 | [范围与目标](00-scope.md) | 做什么、不做什么、验收标准 | 所有人 |
| 01 | [总体架构](01-architecture.md) | 分层、模块、依赖规则、目录结构 | 所有人 |
| 02 | [交互模型](02-interaction-model.md) | 输入类别、归一化事件、手势、焦点、反馈 | UI / 前端 |
| 03 | [输入适配层](03-input-adapters.md) | Qt 输入适配、SDL3 手柄、平台投递矩阵 | 客户端 |
| 04 | [文本输入](04-text-input.md) | IME 契约、验收清单 | UI / 客户端 |
| 05 | [动作与绑定](05-actions-and-bindings.md) | Intent、ActionMap、上下文栈、默认键位 | UI / 客户端 |
| 06 | [视频效果面](06-video-effect.md) | libmpv、渲染集成、HDR 分阶段 | 客户端 / 媒体 |
| 07 | [音频效果面](07-audio-effect.md) | 输出、路由、直通、时钟 | 媒体 |
| 08 | [状态契约](08-state-contract.md) | Commands / Status、线程、错误模型 | 客户端 |
| 09 | [UI 规格](09-ui-spec.md) | MPC-HC 风格布局、菜单、选项窗口、令牌 | UI |
| 10 | [构建与发布](10-build-release.md) | 依赖、CMake、打包、CI | 构建 |
| 11 | [测试与质量](11-testing.md) | 测试矩阵、录制回放、性能预算 | QA / 所有人 |
| 12 | [架构决策记录](12-adr.md) | ADR-001..010，含被否方案 | 所有人 |
| 13 | [设计评审报告](13-design-review.md) | **冲突检查结论**、已修正项、遗留风险 | 所有人 |
| 14 | [术语表](14-glossary.md) | 名词定义 | 所有人 |
| 15 | [文档到代码映射](15-implementation-map.md) | 每条契约的实现位置与状态 | 所有人 |
| 16 | [Android 首版](16-android.md) | 命令行工具链、NullPlayer APK、验收清单 | 客户端 / 构建 |
| 17 | [管线架构](17-pipeline-architecture.md) | **NativePipeline（FFmpeg + libplacebo/Vulkan）**、契约、叠加、HDR/音频、阶段计划 | 所有人 |
| 18 | [MDK 可选后端](18-mdk-backend.md) | HDR + UI 叠加方案的实测评估（Vulkan WIP、D3D11 可行） | 所有人 |
| 19 | [远程输入 Agent 指南](19-remote-input-agent-guide.md) | HTTP 输入、锁、虚拟光标、**截图规范** | Agent / QA / 客户端 |

## 三条不可违反的规则

1. **业务代码不认平台。** 业务代码（`src/core`、`src/ui`）中禁止出现 `#ifdef _WIN32`、`QSysInfo`、`Qt.platform.os`。
2. **交互面走框架，效果面走自研。** 输入、文本、焦点、无障碍由 Qt 提供；解码、渲染、输出由 libmpv 提供。
3. **两者只通过平台无关的契约通信。** 命令 `PlayerCommand`，状态 `PlayerStatus`，二者都不含平台类型。

## 版本

| 版本 | 范围 | 状态 |
|---|---|---|
| v0.1 | Windows 桌面：原生窗口 + HDR、画面滤镜、深色 UI、侧栏 | 开发中 |
| v0.2 | Android：NullPlayer APK（UI/输入/IME）、SurfaceView + 音频焦点 | 进行中 |
| v0.3 | Linux：Wayland/X11 + PipeWire | 规划 |
| v0.4 | `agent-ffmpeg` 分支：FFmpeg + libplacebo/Vulkan 管线（见 [17](17-pipeline-architecture.md)） | 设计完成 / 待实施 |
| v1.0 | 三平台一致性验收 + Linux HDR | 规划 |

变更本目录下任何契约类文档（01/02/04/05/08）必须同步更新 [13-design-review.md](13-design-review.md)。
