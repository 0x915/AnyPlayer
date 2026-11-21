import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import "screens"
import "components"
import "theme/Theme.js" as Theme

ApplicationWindow {
    id: window
    visible: true
    width: 1100
    height: 700
    minimumWidth: 480
    minimumHeight: 320
    color: Theme.bg
    title: qsTr("cpAnyPlayer")

    property var activeScreenItem: loader.item

    Connections {
        target: app
        function onFullscreenChanged() {
            window.visibility = app.fullscreen ? Window.FullScreen : Window.Windowed
        }
        function onConfirmRequested() {
            var item = window.activeFocusItem
            if (item && item.clicked)
                item.clicked()
        }
        function onFocusMoveRequested(direction) {
            var item = window.activeFocusItem
            if (!item) {
                if (loader.item)
                    loader.item.forceActiveFocus()
                return
            }
            var next = item.nextItemInFocusChain(direction > 0)
            if (next)
                next.forceActiveFocus()
        }
    }

    FileDialog {
        id: fileDialog
        title: qsTr("打开媒体文件")
        nameFilters: [qsTr("媒体文件 (*.mp4 *.mkv *.webm *.mov *.avi *.ts *.flv *.m4v)"),
                      qsTr("所有文件 (*)")]
        onAccepted: app.openUrl(selectedFile)
    }

    Loader {
        id: loader
        anchors.fill: parent
        sourceComponent: {
            switch (app.screen) {
            case "player":   return playerScreen
            case "settings": return settingsScreen
            case "about":    return aboutScreen
            default:         return homeScreen
            }
        }
    }

    Component { id: homeScreen;     HomeScreen {} }
    Component { id: playerScreen;   PlayerScreen {} }
    Component { id: settingsScreen; SettingsScreen {} }
    Component { id: aboutScreen;    AboutScreen {} }

    Popup {
        id: openUrlPopup
        modal: true
        anchors.centerIn: parent
        width: Math.min(520, window.width - 48)
        padding: Theme.spacingL
        background: Rectangle {
            color: Theme.surface
            radius: Theme.radiusL
        }
        onOpened: {
            app.setDialogOpen(true)
            urlField.forceActiveFocus()
        }
        onClosed: app.setDialogOpen(false)

        ColumnLayout {
            anchors.fill: parent
            spacing: Theme.spacingM

            Text {
                text: qsTr("打开地址")
                color: Theme.text
                font.pixelSize: Theme.fontL
                font.weight: Font.DemiBold
            }
            CpapTextField {
                id: urlField
                Layout.fillWidth: true
                placeholderText: qsTr("https:// 或 file:// 地址")
                onAccepted: {
                    if (text.length > 0) {
                        app.openUrl(text)
                        openUrlPopup.close()
                    }
                }
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                spacing: Theme.spacingS
                CpapButton { text: qsTr("取消"); onClicked: openUrlPopup.close() }
                CpapButton {
                    text: qsTr("打开")
                    primary: true
                    onClicked: {
                        if (urlField.text.length > 0) {
                            app.openUrl(urlField.text)
                            openUrlPopup.close()
                        }
                    }
                }
            }
        }
    }

    Connections {
        target: app
        function onOpenFileRequested() { fileDialog.open() }
        function onOpenUrlRequested() {
            urlField.text = ""
            openUrlPopup.open()
        }
    }

    // 全局 Toast
    Rectangle {
        id: toast
        visible: app.toast.length > 0
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.spacingL * 3
        width: toastText.implicitWidth + Theme.spacingL * 2
        height: toastText.implicitHeight + Theme.spacingM
        radius: height / 2
        color: "#CC24272E"
        Text {
            id: toastText
            anchors.centerIn: parent
            text: app.toast
            color: Theme.text
            font.pixelSize: Theme.fontM
        }
        Behavior on opacity { NumberAnimation { duration: Theme.durationFast } }
        opacity: visible ? 1 : 0
    }
}
