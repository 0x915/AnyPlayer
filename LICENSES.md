# 许可证

本项目以 **LGPL-2.1-or-later** 发布。

## 运行时依赖

| 组件 | 版本 | 许可 | 链接方式 | 合规要求 |
|---|---|---|---|---|
| Qt 6 | 6.8.3 LTS | LGPLv3（或商业） | 动态链接 | 随包提供 LGPLv3 文本；允许用户替换 Qt 库 |
| FFmpeg | 8.x（`--disable-gpl`） | LGPL-2.1-or-later | 动态链接 | 未启用 GPL-only 组件；随包提供许可文本与源码获取方式 |
| libplacebo | 7.x | LGPL-2.1-or-later | 动态链接 | 内部静态链接 glslang（BSD/Apache-2.0 等），随包提供许可文本 |
| libass | 0.17.x | ISC | 动态链接 | 随包提供许可文本 |
| FreeType | 2.x | FTL（或 GPLv2，本项目选 FTL） | 动态链接 | 保留版权声明 |
| HarfBuzz | 1x.x | MIT | 动态链接 | 保留版权声明 |
| FriBidi | 1.x | LGPL-2.1-or-later | 动态链接 | 动态链接、可替换 |
| libunibreak | 6.x | MIT（zlib 可选） | 静态链接进 libass | 保留版权声明 |
| libsmb2 | 6.3.2 | LGPL-2.1-or-later | 动态链接（`smb2.dll`） | 允许用户替换；随包提供许可文本 |
| libdsm | 0.4.3 | LGPL-2.1-or-later | 动态链接（`dsm.dll`） | 允许用户替换；随包提供许可文本 |
| libtasn1 | 4.19.0 | LGPL-2.1-or-later | 静态链接进 `dsm.dll` | 随包提供许可文本 |
| libcurl | 8.11.1 | MIT | 动态链接（`libcurl.dll`） | 保留版权声明 |
| libssh2 | 1.11.1 | BSD-3-Clause | 动态链接（`libssh2.dll`） | 保留版权声明 |
| mbedTLS | 3.6.2 | Apache-2.0 | 静态链接进 `libssh2.dll` / `libcurl.dll` | 保留版权与 NOTICE |
| CA 证书包 | curl.se `cacert.pem` | MPL-2.0（数据） | 运行时文件 | 保留来源说明 |
| Vulkan-Loader | 1.4.x | Apache-2.0 | 动态链接（随驱动/系统） | 保留版权声明 |
| SDL3 | 3.2.x | zlib | 可选，动态链接 | 保留版权声明 |

## 构建期依赖

| 组件 | 许可 |
|---|---|
| CMake | BSD-3-Clause |
| Ninja | Apache-2.0 |
| MSVC 运行库 | 随 Visual Studio 许可分发 |

## 发布检查

- [ ] `licenses/` 目录包含上述全部许可文本
- [ ] Qt 为动态链接（不静态链接）
- [ ] FFmpeg / libplacebo / libass 等依赖均为动态链接，且未启用 GPL-only 功能
- [ ] 网络共享运行库（`smb2.dll` / `dsm.dll` / `libcurl.dll` / `libssh2.dll` / `cacert.pem`）随包分发
- [ ] 关于页展示版本与第三方组件
