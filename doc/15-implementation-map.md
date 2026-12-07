# 15 · 文档到代码的映射

> 用于评审：每一条契约都能在代码里找到对应实现。

## 0. 分支说明

| 分支 | 内容 |
|---|---|
| `agent` | 历史分支：libmpv 实现（`vo=gpu-next` 原生窗口 / FBO 回退），仅作参照 |
| `agent-ffmpeg` | [17 · 管线架构](17-pipeline-architecture.md)：FFmpeg + libplacebo/Vulkan（`NativePipeline`），契约与平台垫片分阶段落地 |

## 1. 契约映射

| 文档 | 契约 | 代码 | 状态 |
|---|---|---|---|
| [02](02-interaction-model.md) §2 | `InputEvent` | `src/input/include/cpap/input/input_event.h` | ✅ |
| [02](02-interaction-model.md) §2.1 | `DeviceProfile` | 同上 | ✅ |
| [02](02-interaction-model.md) §2.3 | 组件级输入作用域 | `input_scope.h/.cpp`、各组件 `InputScope` | ✅ |
| [02](02-interaction-model.md) §3 | 手势阈值 + 单击延迟 | `gesture_recognizer.h/.cpp` | ✅ |
| [03](03-input-adapters.md) §2 | Qt 适配 | `src/input/src/input_router.cpp` | ✅ |
| [03](03-input-adapters.md) §3.2 | SDL3 手柄 | `src/input/sdl3/` | ✅（可选编译） |
| [03](03-input-adapters.md) §3.3 | Android 手柄 | 计划 `src/input/android/` | ⏳ v0.2 |
| [04](04-text-input.md) §3 | 文本框包装 | `components/MpcTextField.qml` | ✅ |
| [05](05-actions-and-bindings.md) §2 | `ActionId` | `src/input/include/cpap/input/action.h` | ✅ |
| [05](05-actions-and-bindings.md) §3 | 上下文栈 | `context_stack.cpp` | ✅ |
| [05](05-actions-and-bindings.md) §5 | 默认绑定 | `default_bindings.cpp` | ✅ |
| [05](05-actions-and-bindings.md) §5.2 | 左键 = 播放/暂停 | `Main.qml` 视频 `InputScope.bindings` | ✅ |
| [06](06-video-effect.md) §2 | 视频输出（场景纹理 + GPU 零拷贝） | `backend/native/d3d11_video_item.cpp`、`video_texture_item.cpp` | ✅ |
| [06](06-video-effect.md) §3 | **HDR 输出**（`QSG_RHI_HDR=scrgb` + libplacebo 线性 FP16） | `main.cpp`、`placebo_renderer.cpp` | ✅ 实测 `pq|bt.2020` |
| [06](06-video-effect.md) §4 | 回读路径（非 D3D11 / 其他平台） | `video_texture_item.cpp`、`PlaceboRenderer::readbackFrame` | ✅ |
| [06](06-video-effect.md) §4.1 | 渲染 API（锁定 Vulkan/D3D11 设备共享） | `src/pipeline/vulkan/`、`src/pipeline/d3d11_context.*` | ✅ |
| [06](06-video-effect.md) §5 | 画面滤镜 | `AppController::applyVideoSettings` | ✅ |
| [07](07-audio-effect.md) | 音频后端 | `src/pipeline/platform/win32/wasapi_sink.cpp`（AAudio/PipeWire 分阶段） | ✅ Windows |
| [08](08-state-contract.md) §2 | `PlayerStatus` | `player_status.h` | ✅ |
| [08](08-state-contract.md) §3 | `IPlayerBackend` | `player_backend.h` | ✅ |
| [08](08-state-contract.md) §4 | `PlayerService` | `player_service.cpp` | ✅ |
| [09](09-ui-spec.md) §1 | 无菜单/状态栏布局 | `Main.qml` | ✅ |
| [09](09-ui-spec.md) §1.1 | 无系统窗口外壳 | `Main.qml` + `WindowControl.qml` | ✅ |
| [09](09-ui-spec.md) §1.2 | 高分屏 / 分数缩放 | `app.manifest`、`CMakeLists.txt`、`VideoSurfaceTexture.qml` | ✅ |
| [09](09-ui-spec.md) §2 | 图标工具栏 | `MpcControlBar.qml` + `icons/*.svg` | ✅ |
| [09](09-ui-spec.md) §3 | 右键菜单 | `MpcContextMenu.qml` | ✅ |
| [09](09-ui-spec.md) §5 | 侧面板容器 | `SidePanel.qml`（播放列表 / 信息 / 字幕标签页） | ✅ |
| [09](09-ui-spec.md) §1.4 | 窗口尺寸模式（动态/固定）+ 侧板栏分屏/悬浮 | `Main.qml`（`windowSizeMode`/`sidePanelMode`）、`OptionsPanel.qml` | ✅ |
| [09](09-ui-spec.md) §6 | 选项窗口（MPC-HC 树形结构） | `OptionsPanel.qml`、`OptionsDialog.qml` | ✅（部分页面占位） |
| [09](09-ui-spec.md) §1.3 | 内嵌 UI 模式（浮动面板 + 侧板栏） | `AppController::uiMode`、`FloatingPanel.qml`、`Main.qml` | ✅ |
| [09](09-ui-spec.md) §2.2 | 可调工具栏布局 | `ToolbarCatalog.js`、`MpcControlBar.qml`、`OptionsPanel.qml` | ✅ |
| [09](09-ui-spec.md) §2.3 | 章节刻度 / 进度条帧预览 | `player_status.h`、`PlayerService::chapters`、`MpcSeekBar.qml`、`PreviewBubble.qml` | ✅ |
| [09](09-ui-spec.md) §2.3 | 帧预览的第二路解码（含 HDR 色调映射） | `backend/native/preview_thumbnailer.*`、`pipeline/ffmpeg/frame_grabber.*` | ✅ |
| [09](09-ui-spec.md) §6 | 渲染 API / 硬件解码开关 | `main.cpp`、`NativePlayer`、`OptionsPanel` | ✅（重启生效） |
| [09](09-ui-spec.md) §6 | 画面修复 / 伽马调整 | `AppController::applyVideoSettings`、`OptionsPanel` | ✅（libplacebo；RCA 无对应项） |
| [09](09-ui-spec.md) §9 | 动作目录 | `AppController::actionCatalog()` | ✅ |
| [10](10-build-release.md) | 构建 | `CMakeLists.txt`、`scripts/` | ✅ |
| [16](16-android.md) §3 | 平台能力（窗口外壳/原生视频） | `src/platform/platform.h`（`cpap::Platform`）、`app.windowChromeAvailable` | ✅ |
| [16](16-android.md) §2 | Android 命令行工具链 | `scripts/bootstrap-android.ps1`、`scripts/fetch-qt-android.ps1` | ✅ |
| [16](16-android.md) §2 | Android APK 构建 | `scripts/build-android.ps1`、`android/AndroidManifest.xml` | ✅ |
| [16](16-android.md) §3 | Android 视频输出（与 Windows 同一套 NativePipeline） | `backend/native/`、`pipeline/platform/android/` | ⏳ 待真机验证 |
| [16](16-android.md) §4 | 返回键 / 窄屏布局 | `Key::Back`、`MpcControlBar.compact`、`Main.qml` | ✅ |

## 2. 自动化检查

| 文档要求 | 实现 | 状态 |
|---|---|---|
| 上层无平台泄漏（宏/系统头/系统 API/平台 QML 类型） | `scripts/check-no-platform.ps1` | ✅ |
| 输入契约单测 | `tests/test_input.cpp`（14 组） | ✅ |
| 组件输入作用域测试 | `tests/test_input_scope.cpp`（8 组，offscreen） | ✅ |
| QML 语法 | `qmllint` + `.qmllint.ini` | ✅ |
| 状态去重 | `PlayerService::pushStatus` | ✅ |
| 手势：鼠标长按不开菜单 | `testMouseLongPressDoesNotOpenMenu` | ✅ |
| 单击延迟派发 | `testSingleTapDelayed` | ✅ |

## 3. HDR 验证记录

| 项 | 值 |
|---|---|
| 样本 | `samples/hdr10.mp4`（HEVC Main10，PQ/BT.2020） |
| VO | `gpu-next` / `d3d11[p010]` |
| 输出色彩 | `video-out-params` = `pq|bt.2020` |
| 状态 | `srcHdr hdr10` / `outHdr hdr10` |
| 硬解 | `hwdec true` |

## 4. 已知未实现

| 项 | 文档位置 | 计划 |
|---|---|---|
| Android 手柄适配 | [03](03-input-adapters.md) §3.3 | v0.2 |
| 快捷键重绑定 UI | [05](05-actions-and-bindings.md) §8 | 后续（框架已就绪） |
| 触摸拖动 seek / 亮度手势 | [09](09-ui-spec.md) §9 | 后续 |
| 减少动效 | [09](09-ui-spec.md) §12 | 后续 |
| 空间导航（手柄按几何最近） | [02](02-interaction-model.md) §4.3 | v1.0 |
| 侧面板具体内容（播放列表等） | [09](09-ui-spec.md) §5 | 容器已就绪（播放列表 / 信息 / 字幕），播放列表数据源后续 |
| 选项页：格式关联 / 主题切换 | [09](09-ui-spec.md) §6 | 占位界面已保留下一步接入 |
| 进度条位图缩略图 | [09](09-ui-spec.md) §2.3 | 时间/章节气泡已实现；位图需第二路解码 |
| madVR 专有滤镜（RCA 等） | [09](09-ui-spec.md) §6 | libplacebo 无对应实现，以去色带/锐化/抗振铃替代 |
| 选项页：外部滤镜 / Web 界面 / Logo | [09](09-ui-spec.md) §6 | 占位界面（尚未实现） |
| 位图字幕（PGS / DVD） | [17](17-pipeline-architecture.md) §6.5 | 解码器已识别并跳过；需要位图叠加路径 |
| 外部字幕文件（拖入 .srt/.ass） | [17](17-pipeline-architecture.md) §6.5 | `AssEngine::loadScript` 已就绪，缺 UI 入口 |
| 选项页：字幕下载与样式细节 | [09](09-ui-spec.md) §6 | 占位界面 |
| 单实例 | [00](00-scope.md) §4 | v0.2 |

## 5. 管线层映射（agent-ffmpeg）

| 契约 / 文档 | 代码 | 状态 |
|---|---|---|
| [17](17-pipeline-architecture.md) §5 VideoCaps | `src/pipeline/include/cpap/pipeline/video_caps.h` | ✅ 契约已落地（仅头文件） |
| [17](17-pipeline-architecture.md) §5 DecodedFrame / ColorInfo / AudioFormat | `video_frame.h` | ✅ |
| [17](17-pipeline-architecture.md) §6.1 IDecoder | `decoder.h` | ✅ 契约；实现待 S1 |
| [17](17-pipeline-architecture.md) §6.1 IFrameBridge | `frame_bridge.h` | ✅ 契约；win32/android/linux 垫片待 S1/S4/S5 |
| [17](17-pipeline-architecture.md) §6.2 IVideoRenderer | `video_renderer.h` | ✅ 契约；`PlaceboVkRenderer` 待 S1 |
| [17](17-pipeline-architecture.md) §6.3 IVideoSink | `video_sink.h` | ✅ 契约；`SceneTextureSink` 待 S2 |
| [17](17-pipeline-architecture.md) §7 IAudioSink | `audio_sink.h` | ✅ 契约；WASAPI/AAudio/PipeWire 待 S4/S5 |
| [17](17-pipeline-architecture.md) §6.2 RenderSettings | `render_settings.h` | ✅ 契约；与 `video/*` 设置一一对应 |
| [17](17-pipeline-architecture.md) §3 依赖规则 | `src/CMakeLists.txt` 中 `cpap_pipeline_contract`（INTERFACE） | ✅ 头文件目标已挂到 `cpap_player` |
| [17](17-pipeline-architecture.md) §11 S0 | `VideoSurface.qml` 按 caps 选择 | ✅ |
| [17](17-pipeline-architecture.md) §6.3 单设备共享 | `tests/qt_vk_share_test.cpp` | ✅ Qt 场景图跑在我们的 VkDevice 上（像素断言通过） |
| [17](17-pipeline-architecture.md) §11 S2 | `src/backend/native/native_player.cpp`、`video_texture_item.cpp`、`VideoSurfaceTexture.qml` | ✅ `--backend native` 可在既有界面播放（回读呈现，零拷贝待接入） |
| [17](17-pipeline-architecture.md) §6.4 GPU 零拷贝 | `d3d11_context.cpp`、`gpu_video_texture.*`、`d3d11_video_item.*`、`NativePlayer::renderFrameNow` | ✅ Windows 默认：libplacebo 直接渲染进 Qt 的 D3D11 纹理，视频像素不进 CPU（`CPAP_FORCE_READBACK=1` 可回退） |
| [17](17-pipeline-architecture.md) §11 S3 HDR 直通 | `PlaceboVkRenderer::readbackFrame`（FP16）、`NativePlayer::setHdrOutput`、`displayHdrActive()`（DXGI） | ✅ Windows：scRGB 线性 FP16 → Qt HDR 交换链，实测峰值 4.898 |
| [17](17-pipeline-architecture.md) §7 IAudioSink（Windows） | `src/pipeline/platform/win32/wasapi_sink.cpp`、`src/pipeline/ffmpeg/ffmpeg_audio_decoder.cpp` | ✅ float32/多声道/独占优先；音频时钟驱动视频（差 ≤3ms） |
| [17](17-pipeline-architecture.md) §6.5 字幕（libass 独立叠加层） | `src/pipeline/subtitle/ass_engine.*`、`ass_script.*`、`src/pipeline/ffmpeg/ffmpeg_subtitle_decoder.*`、`src/pipeline/platform/*/system_fonts.cpp` | ✅ 完整 ASS（样式/动画/特效/定位）+ 内嵌字体；明文轨道走同一渲染路径，字体/颜色/描边/位置可调 || [17](17-pipeline-architecture.md) §6.6 渲染分辨率与超采样 | `D3d11VideoItem::renderScale`、`NativePlayer::setSurfaceSize`、`video/renderScale` / `subtitles/renderScale` | ✅ 字幕单独超采样（默认 2x，视频分辨率不变）；整帧超采样 1x~3x |
| 发行目录（bin/）运行期依赖 | `src/CMakeLists.txt` 的 `cpap_dist` 目标（`CPAP_PIPELINE_RUNTIME_DLLS`） | ✅ FFmpeg / libplacebo / libass 等 DLL 会随 Release 构建同步进 `bin/`（漏拷会导致 exe 起不来） |
| [18](18-mdk-backend.md) MDK 可选后端 | `tests/mdk_probe.cpp`（`cpap_mdk_probe`，仅 SDK 存在时编译） | ⚠️ 编译/链接/初始化通过；Vulkan 渲染路径实测崩溃（上游 WIP） |


