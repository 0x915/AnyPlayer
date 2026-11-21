# 许可证

本项目以 **LGPL-2.1-or-later** 发布。

## 运行时依赖

| 组件 | 版本 | 许可 | 链接方式 | 合规要求 |
|---|---|---|---|---|
| Qt 6 | 6.8.3 LTS | LGPLv3（或商业） | 动态链接 | 随包提供 LGPLv3 文本；允许用户替换 Qt 库 |
| libmpv | ≥ 0.38 | LGPL-2.1-or-later | 动态链接（`libmpv-2.dll`） | 使用 `-Dgpl=false` 构建；随包提供许可文本 |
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
- [ ] libmpv 为动态链接，且未启用 GPL-only 功能
- [ ] 关于页展示版本与第三方组件
