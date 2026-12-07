# UI 模板

独立的 Vue 3 + TypeScript + Vite + Naive UI 项目，提供 Windows 风格桌面、任务栏和可拖动/缩放的窗口框架。
窗口交互由 `vue3-draggable-resizable` 实现，标题栏支持最小化、最大化/还原和关闭；桌面快捷方式可打开对应页面。

## 快速开始

```sh
cd template
npm install
npm run dev
```

桌面容器位于 `src/components/desktop/DesktopShell.vue`，页面内容放在 `src/views/`，并在 `src/router/index.ts` 注册路由。Naive UI 的配置、消息、对话框、通知和加载条 Provider 已在应用根部接入。

## 常用命令

```sh
npm run dev      # 开发服务器
npm run build    # 类型检查 + 生产构建
npm run lint     # oxlint + ESLint 修复
npm run format   # Prettier 格式化 src/
```

## 推荐 IDE 配置

[VS Code](https://code.visualstudio.com/) + [Vue (Official)](https://marketplace.visualstudio.com/items?itemName=Vue.volar)（禁用 Vetur）。
