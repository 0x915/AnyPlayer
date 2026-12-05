import QtQuick
import QtQuick.Controls
import "../components"
import "../theme/MpcTheme.js" as Mpc

// 传统窗口模式下的选项窗口：只负责承载 OptionsPanel。
// 内嵌 UI 模式下由 Main.qml 直接把 OptionsPanel 放进 FloatingPanel。
Window {
    id: dialog

    objectName: "options"
    property int initialPage: 0
    readonly property alias currentPage: optionsContent.currentPage

    width: 820
    height: 600
    minimumWidth: 680
    minimumHeight: 460
    color: Mpc.face
    title: qsTr("选项") + (app.remoteControlled ? qsTr(" · 远程控制中") : "")
    flags: Qt.Dialog
    // 非模态：选项窗口独立存在，不阻塞播放窗口的点击与快捷键
    modality: Qt.NonModal
    visible: false

    onVisibleChanged: {
        if (visible) {
            optionsContent.openAt(dialog.initialPage)
        }
    }

    OptionsPanel {
        id: optionsContent
        anchors.fill: parent
        onCloseRequested: dialog.close()
    }

    // 每个窗口自己的纯视觉远程光标
    Item {
        anchors.fill: parent
        z: 100000
        enabled: false
        RemoteCursor {
            model: app.remoteCursorFor(dialog)
        }
    }
}
