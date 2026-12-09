// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import "../components"

// 侧板栏的「文件管理器」页：与「文件」标签页共用同一个 FileBrowser。
// 侧板栏通常较窄（< 620），FileBrowser 会自动使用竖屏单页布局；
// 拖宽到 620 以上时切换成「侧栏导航 + 顶部路径」布局。
FileBrowser {
    mode: "auto"
}
