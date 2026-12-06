// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Qt.labs.folderlistmodel
import "../theme/MpcTheme.js" as Mpc

// 左侧板栏的「文件管理器」页：只有目录列表（不带常用位置侧栏）。
//
// 顶部两行：
//   1) 路径输入/复制（居左自动宽度）+ 系统文件选择器（可挑文件夹或文件）
//   2) 搜索（居左自动宽度）+ 媒体过滤器开关
// 列表首行是「返回上级目录」项：已在顶层时保留但置灰禁用。
Item {
    id: root

    /// 当前目录（本地路径，Windows 的 UNC 也走这里）
    property string currentPath: ""
    /// 名称包含过滤
    property string query: ""
    /// 媒体过滤器：激活时只显示内置媒体类型，取消激活显示全部
    property bool mediaOnly: true

    signal fileActivated(string path)

    readonly property var mediaFilters: [
        "*.mp4", "*.mkv", "*.webm", "*.mov", "*.avi", "*.wmv", "*.ts", "*.m2ts", "*.mts",
        "*.flv", "*.m4v", "*.mpg", "*.mpeg", "*.ogv", "*.3gp", "*.rmvb",
        "*.mp3", "*.flac", "*.aac", "*.m4a", "*.opus", "*.wav", "*.ogg", "*.wma", "*.ape",
        "*.dts", "*.ac3",
        "*.ass", "*.ssa", "*.srt", "*.sub", "*.idx", "*.sup", "*.vtt", "*.smi"
    ]

    /// 已经在文件系统顶层（parentPath 返回自身）——「返回上级」项保留但禁用
    readonly property bool atRoot: {
        if (root.currentPath.length === 0)
            return true
        const up = app.parentPath(root.currentPath)
        return up.length === 0 || up.toLowerCase() === root.currentPath.toLowerCase()
    }

    function navigate(path) {
        const wanted = path ? app.normalizeSharePath(path) : ""
        if (wanted.length === 0)
            return
        if (!app.pathIsDir(wanted)) {
            if (app.pathExists(wanted)) {
                // 选的是文件：路由到它所在目录并播放
                root.currentPath = app.parentPath(wanted)
                root.fileActivated(wanted)
            } else {
                app.showToast(qsTr("无法访问：") + wanted)
            }
            return
        }
        root.currentPath = wanted
    }

    function goUp() {
        if (!root.atRoot)
            root.navigate(app.parentPath(root.currentPath))
    }

    /// 首次使用时落到主目录
    function ensurePath() {
        if (root.currentPath.length > 0 && app.pathIsDir(root.currentPath))
            return
        const places = app.standardLocations()
        if (places.home)
            root.currentPath = places.home
        else if (app.localRoots().length > 0)
            root.currentPath = app.localRoots()[0]
    }

    Component.onCompleted: root.ensurePath()

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ---------- 第一行：路径 + 系统选择器 ----------
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: app.hasTouch ? 44 : 36
            color: Mpc.panelHeader

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 6
                anchors.rightMargin: 6
                spacing: 6

                MpcTextField {
                    id: pathField
                    Layout.fillWidth: true
                    Layout.fillHeight: false
                    text: root.currentPath
                    placeholderText: qsTr("路径（可粘贴，回车跳转）")
                    onAccepted: root.navigate(text)
                    Connections {
                        target: root
                        function onCurrentPathChanged() {
                            if (!pathField.activeFocus)
                                pathField.text = root.currentPath
                        }
                    }
                }

                MpcButton {
                    id: pickerButton
                    text: qsTr("选择…")
                    toolTip: qsTr("用系统对话框选择文件夹或文件")
                    onClicked: {
                        // Popup.Item 在跨布局层级时 popup(item) 定位不可靠，直接算坐标：
                        // 菜单右对齐到按钮、出现在按钮正下方。
                        const p = pickerButton.mapToItem(root,
                                                         pickerButton.width - pickerMenu.implicitWidth,
                                                         pickerButton.height + 2)
                        pickerMenu.x = Math.max(0, Math.round(p.x))
                        pickerMenu.y = Math.round(p.y)
                        pickerMenu.open()
                    }
                }
            }
        }

        // ---------- 第二行：搜索 + 媒体过滤器 ----------
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: app.hasTouch ? 44 : 36
            color: Mpc.panel

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 6
                anchors.rightMargin: 6
                spacing: 6

                MpcTextField {
                    Layout.fillWidth: true
                    placeholderText: qsTr("搜索当前目录…")
                    onTextChanged: root.query = text
                }

                MpcButton {
                    id: filterButton
                    text: qsTr("媒体")
                    checkable: false
                    toolTip: root.mediaOnly
                             ? qsTr("媒体过滤器：已启用（只显示内置媒体类型）")
                             : qsTr("媒体过滤器：已关闭（显示全部文件）")
                    onClicked: {
                        root.mediaOnly = !root.mediaOnly
                        app.showToast(root.mediaOnly ? qsTr("媒体过滤器：开") : qsTr("媒体过滤器：关"))
                    }
                    background: Rectangle {
                        radius: app.ui.radius
                        color: root.mediaOnly ? Mpc.accent : (filterButton.hovered ? Mpc.faceHover : "#2A2A2A")
                        border.width: 1
                        border.color: root.mediaOnly ? Mpc.accent : Mpc.border
                    }
                    contentItem: Text {
                        text: filterButton.text
                        color: root.mediaOnly ? "#08131F" : Mpc.text
                        font: filterButton.font
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }
        }

        // ---------- 列表 ----------
        ListView {
            id: fileList
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            ScrollBar.vertical: ScrollBar {}

            // 首行：返回上级目录（顶层时保留、置灰禁用）
            header: Rectangle {
                width: fileList.width
                height: 26
                color: upHover.containsMouse && !root.atRoot ? Mpc.faceHover : "transparent"

                Row {
                    anchors.left: parent.left
                    anchors.leftMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8

                    Text {
                        width: 16
                        text: "↑"
                        color: root.atRoot ? Mpc.textDisabled : Mpc.accent
                        font.pixelSize: 12
                    }
                    Text {
                        text: qsTr("返回上级目录")
                        color: root.atRoot ? Mpc.textDisabled : Mpc.text
                        font.pixelSize: Mpc.fontPx
                        elide: Text.ElideRight
                        width: fileList.width - 120
                    }
                }

                MouseArea {
                    id: upHover
                    anchors.fill: parent
                    hoverEnabled: true
                    enabled: !root.atRoot
                    onClicked: root.goUp()
                }
            }

            model: FolderListModel {
                folder: root.currentPath.length > 0 ? app.pathToUrl(root.currentPath) : ""
                showDirsFirst: true
                showHidden: false
                showDotAndDotDot: false
                nameFilters: root.mediaOnly ? root.mediaFilters : ["*"]
                sortField: FolderListModel.Name
                sortCaseSensitive: false
            }

            delegate: Rectangle {
                required property string fileName
                required property string filePath
                required property bool fileIsDir
                required property int index

                readonly property bool entryShown:
                    !fileName.startsWith(".")
                    && (fileIsDir
                        || root.query.length === 0
                        || fileName.toLowerCase().indexOf(root.query.toLowerCase()) >= 0)

                width: fileList.width
                height: entryShown ? 26 : 0
                visible: entryShown
                color: entryHover.containsMouse ? Mpc.faceHover
                                                : (index % 2 === 0 ? Mpc.bg : Mpc.panel)

                Row {
                    anchors.left: parent.left
                    anchors.leftMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8

                    Text {
                        width: 16
                        text: fileIsDir ? "▣" : "▸"
                        color: fileIsDir ? Mpc.accent : Mpc.textDim
                        font.pixelSize: 12
                    }
                    Text {
                        text: fileName
                        color: Mpc.text
                        font.pixelSize: Mpc.fontPx
                        elide: Text.ElideRight
                        width: fileList.width - 120
                    }
                }

                MouseArea {
                    id: entryHover
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: {
                        if (fileIsDir)
                            root.navigate(filePath)
                        else
                            root.fileActivated(filePath)
                    }
                }
            }
        }
    }

    // 系统文件选择器：一个按钮，两种目标（文件夹 / 文件）
    MpcMenu {
        id: pickerMenu

        MpcMenuItem {
            text: qsTr("选择文件夹…")
            onTriggered: folderPicker.open()
        }
        MpcMenuItem {
            text: qsTr("选择文件…")
            onTriggered: filePicker.open()
        }
    }

    FolderDialog {
        id: folderPicker
        title: qsTr("选择文件夹")
        currentFolder: root.currentPath.length > 0 ? app.pathToUrl(root.currentPath) : ""
        onAccepted: root.navigate(app.localPath(selectedFolder))
    }

    FileDialog {
        id: filePicker
        title: qsTr("选择文件")
        fileMode: FileDialog.OpenFile
        currentFolder: root.currentPath.length > 0 ? app.pathToUrl(root.currentPath) : ""
        nameFilters: root.mediaOnly
                     ? [qsTr("媒体与字幕") + " (*.mp4 *.mkv *.webm *.mov *.avi *.ts *.m2ts *.mp3 "
                        + "*.flac *.aac *.m4a *.opus *.wav *.ass *.ssa *.srt *.sub *.vtt)",
                        qsTr("所有文件") + " (*)"]
                     : [qsTr("所有文件") + " (*)"]
        onAccepted: root.navigate(app.localPath(selectedFile))
    }
}
