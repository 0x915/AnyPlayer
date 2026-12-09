// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import "../theme/MpcTheme.js" as Mpc

// 侧板栏底部标签栏：标签数 ≤ 1 时整条隐藏（没有第二个可选，留着只是噪音）。
// 指示条画在标签顶端（栏在面板底部，内容在上方）。
// 最右端固定一个「停靠到另一侧」按钮：只改设置里的 ui/dockSide，位移由主窗体统一处理。
Rectangle {
    id: bar

    property var model: []
    property int currentIndex: 0
    /// 是否显示「停靠到另一侧」按钮
    property bool showSideToggle: true

    signal tabClicked(int index)
    signal sideToggleRequested()

    readonly property bool hasChoice: model.length > 1
    readonly property int rowHeight: 30
    readonly property int sideButtonWidth: showSideToggle ? rowHeight : 0
    /// 每个标签的最小宽度：低于它就折行，避免标签名被省略成「文件管…」
    readonly property real minTabWidth: app.hasTouch ? 84 : 64
    /// 标签区可用宽度（扣掉右侧的切换按钮列）
    readonly property real tabAreaWidth: Math.max(1, width - sideButtonWidth)
    /// 一行最多放几个 / 一共几行 / 平衡后每行几个 / 每个标签多宽
    readonly property int tabsPerRowMax: Math.max(1, Math.floor(tabAreaWidth / minTabWidth))
    readonly property int rows: model.length > 0
                                ? Math.ceil(model.length / tabsPerRowMax) : 1
    readonly property int tabsPerRow: model.length > 0
                                      ? Math.ceil(model.length / rows) : 1
    readonly property real tabWidth: Math.max(1, Math.floor(tabAreaWidth / tabsPerRow))
    readonly property int barHeight: hasChoice ? rows * rowHeight : 0

    visible: hasChoice
    height: barHeight
    implicitHeight: barHeight
    color: Mpc.panelHeader

    // 与上方内容之间的分隔线（与主窗体边框同色同宽）
    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: bar.separatorWidth
        color: bar.separatorColor
    }

    property real separatorWidth: 2
    property color separatorColor: Mpc.lin("#333333")

    // 一行放不下就折行：Grid 按 tabsPerRow 排布，每格等宽等高，
    // 最后一行没填满也保持同样的标签宽度（不会把剩下几个撑大）。
    Grid {
        anchors.top: parent.top
        anchors.topMargin: bar.separatorWidth
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.rightMargin: bar.sideButtonWidth
        columns: bar.tabsPerRow
        rowSpacing: 0
        columnSpacing: 0

        Repeater {
            model: bar.model

            delegate: Rectangle {
                required property var modelData
                required property int index

                width: bar.tabWidth
                height: bar.rowHeight
                color: tabHover.containsMouse && bar.currentIndex !== index
                       ? Mpc.faceHover : "transparent"

                Text {
                    anchors.centerIn: parent
                    width: parent.width - 8
                    horizontalAlignment: Text.AlignHCenter
                    text: typeof modelData === "string" ? modelData : modelData.label
                    color: bar.currentIndex === index ? Mpc.text : Mpc.textDim
                    font.pixelSize: Mpc.fontSmallPx
                    elide: Text.ElideRight
                }

                Rectangle {
                    visible: bar.currentIndex === index
                    anchors.top: parent.top
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: parent.width
                    height: 2
                    color: Mpc.accent
                }

                MouseArea {
                    id: tabHover
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: bar.tabClicked(index)
                }
            }
        }
    }

    // 快速切换停靠侧：图标指示「移过去之后」的位置；竖跨所有行，位置不随折行变化
    Item {
        visible: bar.showSideToggle
        width: bar.sideButtonWidth
        height: parent.height
        anchors.right: parent.right
        anchors.top: parent.top

        Rectangle {
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            width: 1
            height: Math.max(0, parent.height - 10)
            color: Mpc.border
        }

        MpcIconButton {
            anchors.centerIn: parent
            width: Math.min(20, bar.rowHeight - 8)
            height: width
            iconSource: app.dockSide === "left" ? "qrc:/icons/panel-right.svg"
                                                : "qrc:/icons/panel-left.svg"
            toolTip: app.dockSide === "left" ? qsTr("停靠到右侧") : qsTr("停靠到左侧")
            onClicked: bar.sideToggleRequested()
        }
    }
}
