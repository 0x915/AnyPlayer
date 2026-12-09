// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import "../components"

// 主窗口的「文件」标签页：直接复用 FileBrowser。
// 宽屏时是「左侧位置导航 + 顶部路径」，竖屏时自动切成单页模式。
FileBrowser {
    mode: "auto"
}
