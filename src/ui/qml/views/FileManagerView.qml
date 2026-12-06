// SPDX-License-Identifier: LGPL-2.1-or-later
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Qt.labs.folderlistmodel
import "../theme/MpcTheme.js" as Mpc
import "../components"

// 文件管理器（主窗口内的「文件」标签页，不再是独立窗口）。
//
// 三种入口：
//   · 常用位置 / 磁盘根：本地浏览（FolderListModel）
//   · 手动输入路径：本地目录，或 Windows 的 UNC（\\server\share，SMB1/2/3 由系统处理）
//   · 网络位置：保存的共享；smb:// 在 Windows 上自动转 UNC，其它协议需要后续后端
Item {
    id: view

    /// 当前目录（文件系统本地路径）
    property string currentPath: ""
    /// 双击/回车选中媒体文件时抛出，由 Main 决定怎么播
    signal fileActivated(string path)

    property int sharesRevision: 0
    readonly property var places: app.standardLocations()

    // ---------- 筛选 ----------
    // 默认只看「媒体 + 字幕」：文件管理器的主要用途是挑片子/挑字幕。
    readonly property var filterPresets: [
        { id: "media+sub", label: qsTr("媒体 + 字幕"),
          filters: ["*.mp4", "*.mkv", "*.webm", "*.mov", "*.avi", "*.wmv", "*.ts", "*.m2ts",
                    "*.mts", "*.flv", "*.m4v", "*.mpg", "*.mpeg", "*.ogv", "*.3gp", "*.rmvb",
                    "*.mp3", "*.flac", "*.aac", "*.m4a", "*.opus", "*.wav", "*.ogg", "*.wma",
                    "*.ape", "*.dts", "*.ac3",
                    "*.ass", "*.ssa", "*.srt", "*.sub", "*.idx", "*.sup", "*.vtt", "*.smi"] },
        { id: "video", label: qsTr("仅视频"),
          filters: ["*.mp4", "*.mkv", "*.webm", "*.mov", "*.avi", "*.wmv", "*.ts", "*.m2ts",
                    "*.mts", "*.flv", "*.m4v", "*.mpg", "*.mpeg", "*.ogv", "*.3gp", "*.rmvb"] },
        { id: "audio", label: qsTr("仅音频"),
          filters: ["*.mp3", "*.flac", "*.aac", "*.m4a", "*.opus", "*.wav", "*.ogg", "*.wma",
                    "*.ape", "*.dts", "*.ac3"] },
        { id: "subtitle", label: qsTr("仅字幕"),
          filters: ["*.ass", "*.ssa", "*.srt", "*.sub", "*.idx", "*.sup", "*.vtt", "*.smi"] },
        { id: "all", label: qsTr("所有文件"), filters: ["*"] }
    ]
    /// 当前筛选方案（持久化到 files/filter）
    readonly property int filterIndex: {
        settingsEpoch
        const saved = app.settings.get("files/filter", "media+sub")
        for (let i = 0; i < filterPresets.length; ++i)
            if (filterPresets[i].id === saved) return i
        return 0
    }
    readonly property var activeFilters: filterPresets[filterIndex].filters
    property int settingsEpoch: 0

    // ---------- 排序 ----------
    readonly property var sortFields: [
        { id: "name", label: qsTr("名称"), field: FolderListModel.Name },
        { id: "size", label: qsTr("大小"), field: FolderListModel.Size },
        { id: "type", label: qsTr("类型"), field: FolderListModel.Type },
        { id: "date", label: qsTr("修改时间"), field: FolderListModel.Time }
    ]
    readonly property int sortIndex: {
        settingsEpoch
        const saved = app.settings.get("files/sort", "name")
        for (let i = 0; i < sortFields.length; ++i)
            if (sortFields[i].id === saved) return i
        return 0
    }
    /// true = 降序（从大到小 / 从新到旧）
    readonly property bool sortDescending: {
        settingsEpoch
        return app.settings.get("files/sortDesc", false) === true
    }
    function setSort(index, desc) {
        app.settings.set("files/sort", sortFields[index].id)
        app.settings.set("files/sortDesc", desc)
        settingsEpoch++
    }

    // 名称包含筛选（空 = 不过滤）
    property string nameQuery: ""

    function entryVisible(fileName, fileIsDir) {
        if (fileName.startsWith("."))
            return false
        if (nameQuery.length > 0 && !fileIsDir
                && fileName.toLowerCase().indexOf(nameQuery.toLowerCase()) < 0)
            return false
        return true
    }

    readonly property var shareList: {
        sharesRevision
        try {
            const list = JSON.parse(app.settings.get("files/shares", "[]"))
            return Array.isArray(list) ? list : []
        } catch (e) {
            return []
        }
    }

    function saveShares(list) {
        app.settings.set("files/shares", JSON.stringify(list))
        sharesRevision++
    }

    function navigate(path) {
        if (!path || path.length === 0)
            return
        const wanted = app.normalizeSharePath(path)
        if (!app.pathIsDir(wanted)) {
            if (app.pathExists(wanted))
                view.fileActivated(wanted)   // 选的是文件：直接播放
            else
                app.showToast(qsTr("无法访问：") + wanted)
            return
        }
        view.currentPath = wanted
    }

    function goUp() {
        if (view.currentPath.length > 0)
            navigate(app.parentPath(view.currentPath))
    }

    function openShare(share) {
        if (!share || !share.path)
            return
        const target = app.normalizeSharePath(share.path)
        if (target === share.path && /^[a-z][a-z0-9+.-]*:\/\//i.test(share.path)) {
            app.showToast(qsTr("该协议需要网络后端支持（见 doc/20）"))
            return
        }
        navigate(target)
    }

    Component.onCompleted: {
        if (places.home)
            view.currentPath = places.home
        else if (app.localRoots().length > 0)
            view.currentPath = app.localRoots()[0]
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ---------- 路径栏 ----------
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 40
            color: Mpc.face

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                spacing: 6

                MpcButton {
                    text: qsTr("上级")
                    enabled: view.currentPath.length > 0
                    onClicked: view.goUp()
                }
                MpcButton {
                    text: qsTr("主目录")
                    enabled: view.places.home !== undefined
                    onClicked: view.navigate(view.places.home)
                }
                // 系统原生文件选择器（Qt Quick Dialogs 的原生实现：
                // Windows 上是系统「打开文件」对话框，Android 上是 SAF）
                MpcButton {
                    text: qsTr("系统选择…")
                    toolTip: qsTr("使用系统文件对话框打开文件")
                    onClicked: systemPicker.open()
                }

                MpcTextField {
                    id: pathField
                    Layout.fillWidth: true
                    Layout.minimumWidth: 120
                    text: view.currentPath
                    placeholderText: qsTr("输入路径，或 \\\\服务器\\共享")
                    onAccepted: view.navigate(text)
                    Connections {
                        target: view
                        function onCurrentPathChanged() {
                            if (!pathField.activeFocus)
                                pathField.text = view.currentPath
                        }
                    }
                }

                MpcButton {
                    text: qsTr("转到")
                    onClicked: view.navigate(pathField.text)
                }
            }
        }

        // ---------- 筛选 / 排序栏 ----------
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 34
            color: Mpc.panel

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                spacing: 6

                Text {
                    text: qsTr("筛选")
                    color: Mpc.textDim
                    font.pixelSize: Mpc.fontSmallPx
                }
                MpcComboBox {
                    id: filterBox
                    Layout.preferredWidth: 140
                    model: view.filterPresets.map(function (p) { return p.label })
                    currentIndex: view.filterIndex
                    onActivated: {
                        app.settings.set("files/filter", view.filterPresets[currentIndex].id)
                        view.settingsEpoch++
                    }
                }

                MpcTextField {
                    id: queryField
                    Layout.fillWidth: true
                    Layout.minimumWidth: 110
                    placeholderText: qsTr("名称包含…")
                    onTextChanged: view.nameQuery = text
                }

                Text {
                    text: qsTr("排序")
                    color: Mpc.textDim
                    font.pixelSize: Mpc.fontSmallPx
                }
                MpcComboBox {
                    id: sortBox
                    Layout.preferredWidth: 110
                    model: view.sortFields.map(function (s) { return s.label })
                    currentIndex: view.sortIndex
                    onActivated: view.setSort(currentIndex, view.sortDescending)
                }

                MpcButton {
                    Layout.preferredWidth: 40
                    text: view.sortDescending ? "↓" : "↑"
                    toolTip: view.sortDescending ? qsTr("降序（点按切换）") : qsTr("升序（点按切换）")
                    onClicked: view.setSort(view.sortIndex, !view.sortDescending)
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // ---------- 左侧：位置 ----------
            Rectangle {
                Layout.preferredWidth: 220
                Layout.fillHeight: true
                color: Mpc.panel

                Flickable {
                    anchors.fill: parent
                    anchors.margins: 6
                    contentHeight: placeColumn.height
                    clip: true

                    Column {
                        id: placeColumn
                        width: parent.width
                        spacing: 2

                        Text {
                            text: qsTr("常用位置")
                            color: Mpc.textDim
                            font.pixelSize: Mpc.fontSmallPx
                            leftPadding: 6
                            topPadding: 4
                        }

                        Repeater {
                            model: [
                                { key: "home", label: qsTr("主目录") },
                                { key: "desktop", label: qsTr("桌面") },
                                { key: "downloads", label: qsTr("下载") },
                                { key: "videos", label: qsTr("视频") },
                                { key: "music", label: qsTr("音乐") },
                                { key: "pictures", label: qsTr("图片") }
                            ]
                            delegate: Rectangle {
                                required property var modelData
                                readonly property string target:
                                    view.places[modelData.key] !== undefined
                                    ? view.places[modelData.key] : ""
                                width: placeColumn.width
                                height: 26
                                radius: app.ui.radius
                                color: placeHover.containsMouse ? Mpc.faceHover : "transparent"
                                Text {
                                    anchors.left: parent.left
                                    anchors.leftMargin: 8
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: modelData.label
                                    color: Mpc.text
                                    font.pixelSize: Mpc.fontPx
                                }
                                MouseArea {
                                    id: placeHover
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    onClicked: view.navigate(target)
                                }
                            }
                        }

                        Text {
                            text: qsTr("磁盘")
                            color: Mpc.textDim
                            font.pixelSize: Mpc.fontSmallPx
                            leftPadding: 6
                            topPadding: 8
                        }

                        Repeater {
                            model: app.localRoots()
                            delegate: Rectangle {
                                required property string modelData
                                width: placeColumn.width
                                height: 26
                                radius: app.ui.radius
                                color: rootHover.containsMouse ? Mpc.faceHover : "transparent"
                                Text {
                                    anchors.left: parent.left
                                    anchors.leftMargin: 8
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - 16
                                    text: modelData
                                    color: Mpc.text
                                    font.pixelSize: Mpc.fontPx
                                    elide: Text.ElideMiddle
                                }
                                MouseArea {
                                    id: rootHover
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    onClicked: view.navigate(modelData)
                                }
                            }
                        }

                        Text {
                            text: qsTr("网络位置")
                            color: Mpc.textDim
                            font.pixelSize: Mpc.fontSmallPx
                            leftPadding: 6
                            topPadding: 8
                        }

                        Repeater {
                            model: view.shareList
                            delegate: Rectangle {
                                required property var modelData
                                required property int index
                                width: placeColumn.width
                                height: 26
                                radius: app.ui.radius
                                color: shareHover.containsMouse ? Mpc.faceHover : "transparent"
                                Text {
                                    anchors.left: parent.left
                                    anchors.leftMargin: 8
                                    anchors.right: parent.right
                                    anchors.rightMargin: 8
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: modelData.name || modelData.path
                                    color: Mpc.text
                                    font.pixelSize: Mpc.fontPx
                                    elide: Text.ElideRight
                                }
                                MouseArea {
                                    id: shareHover
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                                    onClicked: function (mouse) {
                                        if (mouse.button === Qt.RightButton) {
                                            const list = view.shareList.slice()
                                            list.splice(index, 1)
                                            view.saveShares(list)
                                        } else {
                                            view.openShare(modelData)
                                        }
                                    }
                                }
                            }
                        }

                        Rectangle {
                            width: placeColumn.width
                            height: 26
                            radius: app.ui.radius
                            color: addHover.containsMouse ? Mpc.faceHover : "transparent"
                            Text {
                                anchors.left: parent.left
                                anchors.leftMargin: 8
                                anchors.verticalCenter: parent.verticalCenter
                                text: qsTr("+ 添加网络位置…")
                                color: Mpc.accent
                                font.pixelSize: Mpc.fontPx
                            }
                            MouseArea {
                                id: addHover
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: shareDialog.open()
                            }
                        }

                        Text {
                            width: parent.width
                            wrapMode: Text.WordWrap
                            topPadding: 8
                            leftPadding: 6
                            rightPadding: 6
                            text: qsTr("Windows 可直接填 \\\\服务器\\共享（SMB1/2/3 走系统，凭据用系统登录）；smb:// 会自动转成 UNC。SFTP / FTP 需要后续网络后端（doc/20）。")
                            color: Mpc.textDisabled
                            font.pixelSize: Mpc.fontSmallPx
                        }
                    }
                }
            }

            // ---------- 右侧：目录内容 ----------
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: Mpc.bg

                ListView {
                    id: fileList
                    anchors.fill: parent
                    clip: true
                    ScrollBar.vertical: ScrollBar {}

                model: FolderListModel {
                    folder: view.currentPath.length > 0 ? app.pathToUrl(view.currentPath) : ""
                    showDirsFirst: true
                    showHidden: false
                    showDotAndDotDot: false
                    nameFilters: view.activeFilters
                    // 排序：目录始终在前（showDirsFirst），其余按所选字段
                    sortField: view.sortFields[view.sortIndex].field
                    sortReversed: view.sortDescending
                    sortCaseSensitive: false
                }

                delegate: Rectangle {
                    required property string fileName
                    required property string filePath
                    required property bool fileIsDir
                    required property int index
                    // 目录始终显示；文件按「扩展名方案 + 名称包含」过滤
                    readonly property bool entryShown: view.entryVisible(fileName, fileIsDir)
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
                        // 目录：单击进入；文件：单击即播放（触屏友好，桌面上也符合「选中即预览」直觉）
                        onClicked: {
                            if (fileIsDir)
                                view.navigate(filePath)
                            else
                                view.fileActivated(filePath)
                        }
                    }
                }
                }   // ListView
            }       // Rectangle（列表底衬）
        }
    }

    // 系统文件对话框（原生：Windows 走系统「打开文件」，Android 走 SAF）
    FileDialog {
        id: systemPicker
        title: qsTr("打开媒体文件")
        fileMode: FileDialog.OpenFile
        currentFolder: view.currentPath.length > 0 ? app.pathToUrl(view.currentPath) : ""
        nameFilters: [
            qsTr("媒体与字幕") + " (*.mp4 *.mkv *.webm *.mov *.avi *.wmv *.ts *.m2ts *.mts "
                + "*.flv *.m4v *.mpg *.mpeg *.ogv *.3gp *.mp3 *.flac *.aac *.m4a *.opus "
                + "*.wav *.ogg *.wma *.ape *.ass *.ssa *.srt *.sub *.idx *.sup *.vtt *.smi)",
            qsTr("所有文件") + " (*)"
        ]
        onAccepted: view.fileActivated(app.localPath(selectedFile))
    }

    // 添加网络位置：窗口内的 Popup（不创建子窗口）
    Popup {
        id: shareDialog
        anchors.centerIn: parent
        width: 460
        height: 200
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape

        background: Rectangle {
            color: Mpc.face
            border.width: 1
            border.color: Mpc.border
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 14
            spacing: 10

            Text {
                text: qsTr("添加网络位置")
                color: Mpc.text
                font.pixelSize: Mpc.fontPx + 1
                font.bold: true
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Text {
                    text: qsTr("名称")
                    color: Mpc.textDim
                    font.pixelSize: Mpc.fontPx
                    width: 36
                }
                MpcTextField {
                    id: shareName
                    Layout.fillWidth: true
                    placeholderText: qsTr("例如：家里的 NAS")
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Text {
                    text: qsTr("路径")
                    color: Mpc.textDim
                    font.pixelSize: Mpc.fontPx
                    width: 36
                }
                MpcTextField {
                    id: sharePath
                    Layout.fillWidth: true
                    placeholderText: "\\\\server\\share   或   smb://server/share"
                }
            }

            Item { Layout.fillHeight: true }

            RowLayout {
                Layout.alignment: Qt.AlignRight
                spacing: 8
                MpcButton {
                    text: qsTr("取消")
                    onClicked: shareDialog.close()
                }
                MpcButton {
                    text: qsTr("添加")
                    enabled: sharePath.text.length > 0
                    onClicked: {
                        const list = view.shareList.slice()
                        list.push({
                            name: shareName.text.length > 0 ? shareName.text : sharePath.text,
                            path: sharePath.text
                        })
                        view.saveShares(list)
                        shareName.text = ""
                        sharePath.text = ""
                        shareDialog.close()
                    }
                }
            }
        }
    }
}
