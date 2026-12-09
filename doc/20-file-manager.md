# 20 · 文件管理器与网络位置

> 目标：**唯一主窗口**内的「文件」标签页既能浏览本地磁盘，也能打开网络共享
> （SMB1/2/3、SFTP、FTP 等）。不引入子窗口，也不把平台专有对话框当成主路径。

## 1. 结构位置

```
ApplicationWindow（唯一窗口）
└ RowLayout
   ├ 侧板栏占位（面板停靠在左时 = 面板宽，否则 0）
   ├ ColumnLayout  ←「播放窗口组件」+ 视图栈
   │    ├ 标题栏：文件名 | 播放器 / 设置 / 文件 标签 | 最小化/最大化/关闭
   │    ├ 播放器视图（画面 + 进度条 + 工具栏）
   │    ├ 设置视图（打包原 OptionsPanel，不再是独立 Window）
   │    └ 文件视图（本文档）
   └ 侧板栏占位（面板停靠在右时 = 面板宽，否则 0）

SidePanel（单实例，停靠侧由 ui/dockSide 决定）
   └ 文件管理器 / 播放列表 / 信息 / 字幕（Tab）
```

侧板栏的**第一个页签就是文件管理器**（`components/PanelFileBrowser.qml`），
与本文档的「文件」视图（`views/FileManagerView.qml`）都是 `components/FileBrowser.qml`
的薄包装，复用同一套路径/筛选/排序/搜索/聚合/网络位置能力；
面板停靠在左还是右由 `设置 → 界面 → 窗口 → 侧板栏位置` 决定，另一侧不显示。

三条硬性约束：

1. **只有一个顶层窗口**。设置、文件、右键菜单、下拉框都用窗口内的 `Popup.Item`，
   不使用 `Popup.Window` / `Dialog` 子窗口；系统文件选择器只作为「⋯ → 选择…」的
   辅助入口，目录浏览的主路径不依赖它；
2. 文件视图与播放视图共享同一套输入（`InputScope` / `ActionId`），触摸与键鼠一致；
3. 网络访问一律通过「路径」抽象：本地路径、UNC 路径、`scheme://` URL 都先经过
   `AppController::normalizeSharePath()`；`scheme://` 由自带客户端处理，直接 UNC
   路径仍交给系统。

## 2. 当前能力（已实现）

模型层（C++，`src/app/file_list_model.*`、`src/app/file_places_model.*`，不写平台判断）：

| 类型 | 作用 |
|---|---|
| `FileListModel` | 目录列举、过滤、排序、**按主干聚合**、本层/递归搜索；QML 侧一个浏览器一份 |
| `FilePlacesModel` | 位置列表：收藏 / 常用位置 / 磁盘 / 网络位置；收藏与网络位置持久化 |

| 能力 | 实现 |
|---|---|
| 本地目录浏览 | `FileListModel`：`QDir` + `QFileInfo` + `QFileSystemWatcher`（目录变化 180ms 去抖刷新）；隐藏项（含 `.` 开头）不列出 |
| **双形态布局** | `FileBrowser.qml`：宽屏（≥620）= 左侧位置导航 + 顶部面包屑；竖屏/窄栏 = 单页列表，位置收进抽屉，路径/搜索/过滤分行 |
| **路径跳转** | `PathBar.qml`：面包屑点击直达任一级；✎ 或双击面包屑切换成文本框，回车跳转；`smb://` / `smb1://` / `sftp://` / `ftp://` / `webdav` 显示成协议面包屑（不显示密码） |
| **筛选** | 方案下拉持久化到 `files/filter`：`media+sub`（默认）/ `video` / `audio` / `subtitle` / `all`；另有名称包含（不区分大小写） |
| **排序** | 顶部列标题（名称 / 类型 / 大小 / 修改时间）点击排序，再点同一列切换方向；也可用工具栏字段下拉 + 方向按钮。持久化到 `files/sort`、`files/sortDesc`；目录恒在前；名称用 `QCollator`（自然排序、忽略大小写） |
| **元数据列选择** | 列表顶部有列标题（与行内固定列宽对齐）；宽屏工具栏「列」菜单（竖屏走「⋯ → 列显示…」）勾选 类型 / 大小 / 修改时间 / 搜索结果所在目录；持久化到 `files/columns`（JSON）。窄宽度下仍会自动隐藏放不下的列，保证文件名可读 |
| **本层 / 递归搜索** | 搜索框 + 「本层/递归」开关（`files/searchScope`）；递归搜索在 `QThreadPool` 工作线程用 `QDirIterator`，结果按 generation 丢弃过期请求，最多 2000 条 |
| **关联文件聚合** | 同主干（`movie.mkv` + `movie.chs.srt` + `movie.5.1.ac3`）折叠到视频组，组头显示子项数，可展开/收起；规则在 C++，见 §5 |
| **收藏** | 目录/文件的收藏与取消（头部 ★ 收藏当前目录；行右键菜单收藏文件）；持久化到 `files/favorites` |
| **卷 / 网络位置** | 卷来自 `Platform::storageVolumes()`（名称 + 可用/总量）；网络位置存 `files/shares`，支持 `\\server\share`（系统路径）和 `smb://` / `smb1://` / `sftp://` / `ftp(s)://` / `http(s)://`（自带客户端，见 §3）；用户名/密码在「添加网络位置」里填写，密码只保存在内存 |
| **网络列举** | SMB2/3（libsmb2）、SMB1（libdsm）、SFTP/FTP/FTPS/WebDAV（libcurl+libssh2）；在工作线程完成，失败回到「网络位置不可用」 |
| **系统选择** | 「⋯ → 选择文件夹/文件…」调用 `FolderDialog` / `FileDialog`（Windows 原生对话框、Android SAF）；选中后回到浏览器 |
| **播放** | 单击文件（或搜索结果）发出 `fileActivated(path)`，由 Main 调 `app.openUrl()`，走与「打开文件」同一入口 |

> 所有 `scheme://` 网络位置都走自带客户端（见 §3），不再依赖操作系统的 SMB 重定向器。

## 3. 网络共享客户端（已实现）

**完全平台无关，自带运行库**：

| 协议 | 库 | 用途 | 许可 |
|---|---|---|---|
| SMB2 / SMB3 | `libsmb2` 6.3.2 | 目录列举 + 自定义 AVIO 读取 | LGPL-2.1+ |
| SMB1 (CIFS) | `libdsm` 0.4.3（含 `libtasn1`） | 老 NAS 的目录列举 + 读取 | LGPL-2.1+ |
| SFTP / FTP / FTPS / HTTP(S) / WebDAV | `libcurl` 8.11.1 + `libssh2` 1.11.1 + `mbedTLS` 3.6.2 | 目录列举（SFTP 长列表 / FTP MLSD·LIST / WebDAV PROPFIND） | MIT / BSD / Apache-2.0 |

所有库都跨 Windows / Linux / macOS / Android：

- `libsmb2`：纯 C，自带 MD4/AES/HMAC，三平台 + Android 均有官方 CMake 构建；
- `libdsm`：本身是 POSIX 库（Linux/macOS/Android 原生），Windows 由
  `scripts/netshare/libdsm` 的 shims + 两处 Win64 修补支持；
- `libcurl` / `libssh2` / `mbedTLS`：上游均支持 Windows/Linux/macOS/Android；
- `cmake/NetShareDeps.cmake` 同时识别 Windows 的 `.lib/.dll` 和 Unix 的 `.so/.a`，
  Android 静态 `libdsm.a + libtasn1.a + libiconv.a` 会一并链接，`log` 库也会自动加；
- 依赖构建脚本目前是 Windows/MSVC 版；Linux/Android 用各自工具链构建同一组库后，
  把 `include/`、`lib/`、`bin/` 放进 `third_party/deps/netshare` 即可，业务代码不需要改。

接口（`src/pipeline/include/cpap/pipeline/net_file.h`）：

- `Url`：`smb://`、`smb1://`、`sftp://`、`ftp(s)://`、`http(s)://` 的解析、
  默认端口、父目录、`hostKey`、URL 里密码的隐藏；
- `CredentialStore`：按 `scheme://host:port` 存**内存**凭据（密码不落盘）；
- `IFileSystem::list/stat`：供文件管理器；
- `IFileSource::read/seek` + `FfmpegDemuxer` 的 `AVIOContext`：供播放。

行为约定：

1. `smb://` 先走 libsmb2（SMB2/3）；连接/列目录失败时**自动回退**到 libdsm（SMB1）。
   也可以显式写 `smb1://host/share` 强制走 SMB1。
2. `sftp:` / `ftp:` / `http(s):` 的**浏览**走 libcurl；**播放**交给 FFmpeg 自身的
   sftp/ftp/http 协议（`AppController::openUrl` 会把内存凭据拼进交给 FFmpeg 的 URL）。
3. SMB/SMB1 的播放一定经过自定义 AVIO（FFmpeg 不支持 SMB）。
4. 网络目录列举在 `QThreadPool` 工作线程完成，按 generation 丢弃过期结果；
   UI 状态显示「正在连接网络位置…」。网络目录暂不支持递归搜索（按钮禁用）。
5. WebDAV 只做 PROPFIND；不支持 WebDAV 的普通 HTTP 目录会提示服务器不支持。
6. SMB1 使用 libdsm 的 32 位 `off_t`：Windows 上 >2GB 文件的远距离 seek 可能失败，
   新 NAS 请优先用 SMB2/3。
7. 构建依赖：`scripts/build-netshare-deps.ps1`（Windows/MSVC，生成
   `third_party/deps/netshare`）；发行包只带 `dsm.dll` / `smb2.dll` /
   `libcurl.dll` / `libssh2.dll` / `cacert.pem`。Linux/Android 使用同一套
   `src/pipeline/net` 代码，但需要用各自的工具链重建这些库（CMake 探测逻辑已兼容）。

`check-no-platform.ps1` 仍为 0 命中：协议库调用都在 `src/pipeline/net/`，业务层不写平台判断。

## 4. 验收

- 手机（Android）：无系统文件对话框的前提下，能浏览 `/sdcard` 与 SAF 授权目录；
- 桌面：SMB1 / SMB2/3、SFTP、FTP 各连通一台真实服务器，能列目录、能直接播放视频；
  （当前 Windows 开发机已用本地 FTP 服务器验证「浏览 → 播放」全链路；SMB1/SMB2
  需要真实 NAS 或开启 SMB1 的服务器才能做成功路径验收，错误路径已验证不崩溃。）
- 全部网络 I/O 在工作线程，UI 不卡顿（与预览取帧同样的「只保留最新请求」策略）；
- `check-no-platform.ps1` 仍然 0 命中（网络库调用放在 `src/pipeline/net/`，不算业务层平台判断）。

## 5. 现成「文件管理器」库评估（选型结论）

**结论：Qt 生态里没有「平台无关 + 可直接嵌入 + 足够成熟」的文件管理器控件库。**
成熟的是模型/视图这一层；文件管理器本身（Dolphin、Double Commander、FileZilla……）
都是各自实现的。要覆盖本文档的能力清单，最省的是「Qt 自带积木 + 自己一层薄模型」。

| 候选 | 能直接给什么 | 缺什么 | 许可 / 依赖 | 结论 |
|---|---|---|---|---|
| **`QFileSystemModel`**（Qt 6 在 QtGui，可直接喂 QML） | 目录树 + 懒加载、`QFileSystemWatcher` 自动刷新、名称过滤、按名称/大小/类型/时间排序、图标 | 递归搜索、分组聚合、收藏、卷列表、网络协议；树模型与「扁平 + 可折叠组」的列表语义不合，仍需代理模型 | Qt 本体（LGPL / 商业） | 未采用：只用它底层同款的 `QFileSystemWatcher`，目录列举用 `QDir` 薄模型 |
| **`Qt.labs.folderlistmodel`**（已移除） | QML 原生、`nameFilters` / `sortField` / `showDirsFirst` | **扁平列表**（做不了「视频 + 字幕/音轨」折叠树）、不能递归、只有少量角色 | Qt 本体 | 只够简单列表；分组/搜索需求已由 `FileListModel` 取代 |
| **KDE `KIO` + `KFileItemModel` / `KItemViews`**（Dolphin 底座） | 全协议（smb/sftp/ftp/mtp…）、分组/排序/标签、海量目录性能 | QWidget 世界；KF6 依赖链重（ECM/DBus），Windows 可编但不轻 | LGPL | **不嵌入**，只借鉴分组/排序设计 |
| **`QFileDialog`（非原生模式）** | 现成的路径栏 + 列表 + 过滤 | 只是对话框，不是可嵌入的文件管理器 | Qt 本体 | 仅用于「选择…」 |
| QDirStat / GitHub 上的 qfm 类项目 | — | 磁盘占用工具 / 玩具级 | 各异 | 不采用 |
| `libfm`（PCManFM） | — | GTK 生态 | — | 不采用 |

### 已实现架构（薄模型 + Qt 自带积木，刻意不做高度抽象）

| 文件 | 职责 |
|---|---|
| `src/app/file_list_model.h/.cpp` | `FileListModel`：目录列举、过滤、排序、聚合、递归搜索；**本地目录 + scheme:// 网络目录**（工作线程） |
| `src/app/file_places_model.h/.cpp` | `FilePlacesModel`：收藏 / 常用位置 / 磁盘 / 网络位置；`settings` 属性接 `app.settings` |
| `src/pipeline/include/cpap/pipeline/net_file.h` | 网络 URI / 凭据 / `IFileSystem` / `IFileSource` |
| `src/pipeline/net/*` | `smb_backend`（libsmb2）、`smb1_backend`（libdsm）、`curl_backend`（SFTP/FTP/WebDAV）、`net_file`（解析 + 工厂 + SMB2→SMB1 回退） |
| `src/pipeline/ffmpeg/ffmpeg_demuxer.*` | SMB/SMB1 的自定义 `AVIOContext`；其它网络协议直接交给 FFmpeg |
| `src/platform/platform.*` | 新增 `storageVolumes()`（卷路径 + 名称 + 可用/总字节），平台实现仍只在这里 |
| `src/ui/qml/components/FileBrowser.qml` | 浏览器宿主：头部（路径/搜索/过滤/排序/聚合）、列表、位置抽屉、右键菜单、系统选择、添加网络位置 |
| `src/ui/qml/components/filebrowser/*` | `PathBar`（面包屑 + 编辑框）、`PlaceList`（分组导航）、`FileListHeader`（列标题 + 点击排序）、`FileRow`（单行，含组头/子项）、`ToolChip`（工具栏小按钮） |
| `src/ui/qml/views/FileManagerView.qml`、`components/PanelFileBrowser.qml` | 只做 `FileBrowser { mode: "auto" }` 的薄包装 |
| `tests/test_file_list_model.cpp` | 聚合（取最长视频主干）/ 排序（目录优先 + 降序）/ 递归搜索 / 过滤 |

**模型的角色**（QML 只负责呈现，规则全在 C++）：

- `name / path / isDir / kind`（`dir`/`video`/`audio`/`subtitle`/`file`）/ `sizeBytes / sizeText` /
  `modified / modifiedText / typeText / suffix / stem`
- `isGroup / isChild / depth / childCount / expanded / groupKey`

**聚合规则**（与播放器的同名字幕/音轨匹配保持一致的方向）：

1. 只在「非递归的当前目录」里聚合；递归搜索结果是跨目录的，扁平显示，避免把不同目录的同名文件并组；
2. 视频 = 视频扩展名白名单；字幕/音轨按 `completeBaseName()` 求主干；
3. 附属文件的主干 **等于**某个视频主干，或以 `视频主干 + "."` 开头（`x.chs.srt`、`x.5.1.ac3`）；
4. 多个候选时取**最长**视频主干（`show.cd1.srt` 归 `show.cd1.mkv`，不会归 `show.mkv`）；
5. 组头位置沿用全局排序位置；子项沿用全局排序顺序；展开状态用 `groupKey`（主干小写）记录，换目录时清空。

**搜索**：`searchScope = "here"` 时只是模型内即时过滤；`"recursive"` 时把 `QDirIterator`
放到 `QThreadPool`，跳过隐藏目录、按过滤方案与关键词匹配，结果经 `QMetaObject::invokeMethod`
回 GUI 线程；`searchGeneration_` 递增使过期结果自动丢弃（和预览取帧的「只保留最新请求」同思路）。

**设置键**：`files/filter`、`files/sort`、`files/sortDesc`、`files/group`、`files/searchScope`、
`files/columns`（JSON：type/size/modified/parent 四个布尔）、`files/favorites`（JSON）、
`files/shares`（JSON）。

**视图形态**：`FileBrowser.wide = mode == "wide" || (mode == "auto" && width >= 620)`。
宽屏是「位置导航 + 顶部路径」；窄栏是单页模式（位置抽屉 + 分行工具栏）。
`FileManagerView`（主窗口「文件」页）与 `PanelFileBrowser`（侧板栏页）都用 `auto`，
所以侧板栏拖宽到 620 以上时会切换成宽屏布局，反之亦然。

理由：分组折叠、递归搜索、元数据排序这三件事在任何现成「文件管理器控件」里都最不可控
（要么没有，要么得改别人的模型），而自己这一层只有几百行，且必须和播放器的
同名字幕/音轨匹配规则一致 —— 高度抽象反而是负担。
