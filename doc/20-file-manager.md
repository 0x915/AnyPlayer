# 20 · 文件管理器与网络位置

> 目标：**唯一主窗口**内的「文件」标签页既能浏览本地磁盘，也能打开网络共享
> （SMB1/2/3、SFTP、FTP 等）。不引入子窗口，也不把平台专有对话框当成主路径。

## 1. 结构位置

```
ApplicationWindow（唯一窗口）
└ RowLayout
   ├ 左侧板栏（预留，默认隐藏）
   ├ ColumnLayout  ←「播放窗口组件」+ 视图栈
   │    ├ 标题栏：文件名 | 播放器 / 设置 / 文件 标签 | 最小化/最大化/关闭
   │    ├ 播放器视图（画面 + 进度条 + 工具栏）
   │    ├ 设置视图（打包原 OptionsPanel，不再是独立 Window）
   │    └ 文件视图（本文档）
   └ 右侧板栏（播放列表 / 信息 / 字幕）
```

三条硬性约束：

1. **只有一个顶层窗口**。设置、文件、右键菜单、下拉框都用窗口内的 `Popup.Item`，
   不使用 `Popup.Window` / `Dialog` 子窗口，也不调用系统文件对话框；
2. 文件视图与播放视图共享同一套输入（`InputScope` / `ActionId`），触摸与键鼠一致；
3. 网络访问一律通过「路径」抽象：本地路径、UNC 路径、`scheme://` URL 都先经过
   `AppController::normalizeSharePath()`，再交给播放管线或目录列表。

## 2. 当前能力（已实现）

| 能力 | 实现 |
|---|---|
| 本地目录浏览 | `Qt.labs.folderlistmodel`（已随 Qt 部署），单击进入目录 |
| **系统选择** | 路径栏的「系统选择…」调用 `FileDialog`（Qt Quick Dialogs）：<br>Windows 上是系统原生「打开文件」对话框，Android 上是 SAF；选中后回到播放视图 |
| **筛选** | 方案下拉（默认「媒体 + 字幕」）持久化到 `files/filter`：<br>`media+sub` / `video` / `audio` / `subtitle` / `all`；<br>另有「名称包含」输入框按子串过滤（不区分大小写，目录始终显示） |
| **排序** | 字段下拉（名称 / 大小 / 类型 / 修改时间）+ 方向按钮（↑/↓），持久化到 `files/sort` 与 `files/sortDesc`；<br>目录始终排在文件前面（`showDirsFirst`），名字排序不区分大小写 |
| 常用位置 | `QStandardPaths`：主目录 / 桌面 / 下载 / 视频 / 音乐 / 图片 |
| 磁盘根 | `QStorageInfo::mountedVolumes()`，Windows 上是盘符列表 |
| 直接输入路径 | 路径栏回车，支持 `D:/media`、`\\server\share`、`smb://server/share` |
| 双击/单击媒体文件播放 | `app.openUrl(app.pathToUrl(path))` → 走与「打开文件」同一入口 |
| 网络位置列表 | 存 `files/shares`（JSON），左栏增删，单击打开 |
| SMB1/2/3（Windows） | `smb://host/share` 自动转 `\\host\share`，由**系统重定向器**处理，凭据用系统登录 |

> Android / Linux 上没有系统 SMB 重定向器，因此 `smb://` 目前会提示需要后端。

## 3. 网络后端计划（未实现）

统一抽象（建议放 `src/pipeline/net/`，与平台无关，只做 I/O）：

```cpp
class INetFileSource {          // 只读流，供 FFmpeg 的 AVIOContext 使用
public:
    virtual bool open(const std::string& url, std::string* err) = 0;
    virtual int  read(uint8_t* buf, int bufSize) = 0;
    virtual int64_t seek(int64_t offset, int whence) = 0;
    virtual int64_t size() const = 0;
    virtual void close() = 0;
};

class INetFileSystem {          // 目录浏览，供文件管理器使用
public:
    virtual bool list(const std::string& dir, std::vector<NetEntry>* out,
                      std::string* err) = 0;
    virtual bool isDir(const std::string& path) = 0;
};
```

| 协议 | 建议库 | 许可 | 备注 |
|---|---|---|---|
| SMB2 / SMB3 | `libsmb2` | LGPL-2.1 | Android/Linux 需要；Windows 已由系统提供 |
| SMB1 | `libsmb2`（部分）或不做 | — | 老 NAS 才需要，默认关闭 |
| SFTP | `libssh2` + OpenSSL/BoringSSL | BSD | 需要处理 known_hosts 与密钥 |
| FTP / FTPS | `libcurl` | MIT | 顺带支持 HTTP(S)/WebDAV |

接入方式：

1. **播放**：给 FFmpeg 注册自定义 `AVIOContext`（`avio_alloc_context`），
   把 `INetFileSource` 包成协议处理器；FFmpeg 侧无需重新编译协议支持；
2. **浏览**：`INetFileSystem::list()` 结果映射成与 `FolderListModel` 相同的
   `{ name, path, isDir }`，QML 侧用同一个列表组件渲染（`FileManagerView` 已按此形状实现）；
3. **凭据**：统一存 `QSettings`（Windows 优先用 DPAPI 加密，Android 用 Keystore），
   UI 在「添加网络位置」里增加用户名/密码/密钥字段；
4. **依赖策略**：仍遵守「只带运行库」——`libsmb2`/`libssh2`/`libcurl` 都是动态链接，
   打包进 `bin/`，源码不进仓库；构建脚本按 `scripts/build-*-deps.ps1` 的模式补一份。

## 4. 验收（后续）

- 手机（Android）：无系统文件对话框的前提下，能浏览 `/sdcard` 与 SAF 授权目录；
- 桌面：SMB（UNC）、SFTP、FTP 各连通一台真实服务器，能列目录、能直接播放视频；
- 全部网络 I/O 在工作线程，UI 不卡顿（与预览取帧同样的「只保留最新请求」策略）；
- `check-no-platform.ps1` 仍然 0 命中（网络库调用放在 `src/pipeline/net/`，不算业务层平台判断）。
