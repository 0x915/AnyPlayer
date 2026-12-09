import QtQuick
import Cpap 1.0
import "../components"
import "../theme/MpcTheme.js" as Mpc

// 侧板栏：纯容器（无自己的标题栏、无独立关闭按钮）。
// 标题与窗口边框归主窗体；开关走工具栏两端的按钮（悬浮模式另可按 Esc / 点面板外收起）。
Rectangle {
    id: root

    default property alias content: body.data

    /// 与画面之间的分割线：宽度/颜色跟主窗体边框保持一致（由主窗体传入）
    property real separatorWidth: 2
    property color separatorColor: Mpc.lin("#333333")
    /// 分割线在面板的哪一侧（左侧板栏 = 面向画面的右边缘）
    property bool separatorOnRight: false
    /// 底部圆角（由使用方设置）：内容要让出同高度的空白，
    /// 否则内容自己的直角会盖住主窗体的圆角。
    /// 注意不能从 Rectangle 的 bottomLeftRadius/bottomRightRadius 反推 ——
    /// 它们是 FINAL 属性，绑定拿不到后续赋值。
    property int cornerInset: 0

    color: Mpc.panel

    // 中缝拖动不在这里：它由主窗体用一个**窗口级覆盖层**处理（Main.qml 的 seamGrips）。
    // 原因：中缝必须永远抓得住，而放在面板内部会受面板自身的堆叠/布局影响 ——
    // 面板宽度是绑定驱动的，拖动中会滞后一帧，压在画面上的那半截还可能被画面手势层接走。
    // 这里只画分割线。

    Item {
        id: body
        anchors.fill: parent
        anchors.bottomMargin: root.cornerInset
    }

    // 与画面之间的分割线：属于侧板栏**顶层**（不是标签页内容），
    // 所以任何页签内容（含选中态的指示条）都盖不住它；宽度/颜色与主窗体边框一致。
    // 位置用显式 x 计算，**不要用 `anchors.left/right: 条件 ? ... : undefined`**：
    // 面板换边时那条绑定的 undefined 不一定能把锚解除，两个水平锚同时生效会让
    // 分割线被拉成整块面板宽、盖住全部内容（换边后「面板空白」的根因）。
    Rectangle {
        z: 2
        y: 0
        height: root.height
        width: root.separatorWidth
        x: root.separatorOnRight ? (root.width - width) : 0
        color: root.separatorColor
    }

    // 侧栏输入槽（内容自行处理；未来可绑定列表滚动/右键菜单）
    InputScope {
        anchors.fill: parent
        scopeId: "sidepanel"
        capturesPointer: false
    }
}
