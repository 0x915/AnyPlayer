# 18 · MDK 作为可选后端（HDR + UI 叠加）评估

> 结论先行：**MDK 可以接，但它不能替代本项目的 Vulkan 算法面**。
> MDK 的 Vulkan 渲染路径目前不可用（上游 README 标注 “Vulkan is WIP”，实测崩溃）；
> 它能工作的形态是 **D3D11 foreign context**，即另一条平台专有呈现路径。
> 因此按 ADR-014，它只能是可选后端，默认构建不包含。

## 1. 为什么评估它

需求里有两件事 MDK 天生就做得好，值得我们参考/借用：

| 需求 | MDK 现状 |
|---|---|
| HDR 直通（元数据到显示器） | ✅ 支持 HDR metadata passthrough、HDR↔SDR tone mapping |
| UI 叠加在视频上 | ✅ 可渲染进用户提供的纹理（Qt6 RHI 有官方示例 `mdk-examples/Qt/qmlrhi`） |
| 跨平台 | ✅ Windows / Android / Linux / macOS / iOS … |
| 零拷贝 | ✅ 所有平台，但**Vulkan 标注 WIP** |

## 2. 实测记录（本仓库，Windows / RTX 3070 / Vulkan 1.4.351）

来源：NuGet `mdk 0.40.1.2764`（94.7 MB，含 `include/mdk`、`lib/x64/mdk.lib`、`bin/x64/mdk.dll`）。
探针程序：[tests/mdk_probe.cpp](../tests/mdk_probe.cpp)（`cpap_mdk_probe`，仅当
`third_party/deps/mdk` 存在时编译，不进 ctest）。

| 步骤 | 结果 |
|---|---|
| 编译 + 链接 `mdk.lib` | ✅ |
| `mdk::Player` 构造、`setRenderAPI(VulkanRenderAPI)` | ✅ |
| `setMedia` / `setActiveTracks` / `prepare` | ✅（能读到 1280×720） |
| **`renderVideo()`（rt = 我们的 VkImage）** | ❌ 立即访问违例（0xC0000005） |

`VulkanRenderAPI` 的字段本身就是为这种用法设计的（`rt` 注释原文：
“VkImage? so can use qrhitexture.nativeTexture().object”），说明设计意图正确，
但当前版本实现不可用。

## 3. 可用形态：D3D11（Windows）

`mdk::D3D11RenderAPI` 接受 `ID3D11DeviceChild* rtv`，注释写明
“usually user can provide a texture from gui easily”，即：

```
MDK 解码 → D3D11 纹理（我们的）→ QSGTexture（Qt RHI D3D11 后端）→ QML 合成 UI 浮层
```

这条路能同时满足 HDR 直通与 UI 叠加，但代价明确：

1. Qt 场景图必须切到 **D3D11** 后端（`QSG_RHI_BACKEND=d3d11`），
   而本项目的算法面锁定 Vulkan（ADR-011）。
2. 算法面分叉：滤镜/色调映射由 MDK 内部完成，`RenderSettings` 无法再喂给 libplacebo
   → 违反 C2（一份算法三平台）。
3. D3D11 是平台专有 → 那段代码必须落在 `src/backend/mdk/`（允许平台 API 的位置），
   不能进 `src/pipeline/**`。

## 4. 结论与后续

- **默认路径不变**：FFmpeg 解码 + libplacebo/Vulkan 算法面（Windows/Android/Linux 同一套）。
- **MDK 定位**：可选后端，适用于
  - 需要 Dolby Vision（Profile 5/7 FEL）或 HDR10+ 等 libplacebo 覆盖不足的场景；
  - Windows 上用户愿意接受 D3D11 呈现以换取更完整的 HDR 处理。
- **接入方式**（未来做时）：`MdkPlayer : IPlayerBackend`，放在 `src/backend/mdk/`，
  CMake 开关 `CPAP_BACKEND_MDK`（默认 OFF），`VideoCaps` 如实声明
  `sink=D3D11 纹理 / hdrPassthrough=true`，UI 侧零改动。
- **不要再尝试 MDK + Vulkan**，直到上游移除 WIP 标注。

## 5. 依赖获取

```powershell
# NuGet 预编译包（含 Windows/Android/Linux 库与头文件）
curl -L -o third_party/deps/dl/mdk.nupkg `
  https://api.nuget.org/v3-flatcontainer/mdk/0.40.1.2764/mdk.0.40.1.2764.nupkg
# 解包后把 include/ lib/x64/ bin/x64/ 拷到 third_party/deps/mdk/
```

许可：MDK 对开源/非商业软件免费（见 SDK 头注释），闭源分发需授权 —— 与本项目
「开源不盈利、只带运行库」的定位相容，但**不能进默认构建**（ADR-014）。
