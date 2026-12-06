// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import "../theme/MpcTheme.js" as Mpc

// 侧板栏底部标签栏：标签数 ≤ 1 时整条隐藏（没有第二个可选，留着只是噪音）。
// 指示条画在标签顶端（栏在面板底部，内容在上方）。
Rectangle {
    id: bar

    property var model: []
    property int currentIndex: 0

    signal tabClicked(int index)

    readonly property bool hasChoice: model.length > 1

    visible: hasChoice
    height: hasChoice ? 30 : 0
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
    property color separatorColor: "#333333"

    Row {
        anchors.fill: parent
        anchors.topMargin: bar.separatorWidth

        Repeater {
            model: bar.model

            delegate: Rectangle {
                required property var modelData
                required property int index

                width: bar.width / Math.max(1, bar.model.length)
                height: parent.height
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
}
