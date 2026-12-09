import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Cpap.Files 1.0
import "../theme/MpcTheme.js" as Mpc
import "filebrowser"

// 可复用的文件浏览器（doc/20 §5）。
//
// 两种布局：
//   · 宽屏（wide）：左侧「位置」导航 + 顶部面包屑路径 + 工具栏 + 列表；
//   · 竖屏（narrow）：单页列表，「位置」收进覆盖式抽屉，路径 / 搜索 / 过滤分行。
//
// 能力全部来自薄模型（FileListModel / FilePlacesModel）：
//   卷与网络位置、收藏、路径跳转、类型过滤、名称/类型/大小/时间排序、
//   本层或递归搜索、按「视频主干」聚合字幕与音轨（可折叠）。
Item {
    id: root

    /// "auto"（按宽度决定）/ "wide" / "narrow"
    property string mode: "auto"
    /// 首次进入时的目录（空 = 主目录 / 首个卷）
    property string initialPath: ""

    readonly property bool wide: mode === "wide" || (mode === "auto" && width >= 620)
    readonly property bool narrow: !wide

    property alias directory: listModel.directory
    property alias filterMode: listModel.filterMode
    property alias sortField: listModel.sortField
    property alias sortDescending: listModel.sortDescending
    property alias groupRelated: listModel.groupRelated
    property alias searchScope: listModel.searchScope
    property alias nameQuery: listModel.nameQuery

    property bool currentIsFavorite: false
    /// 收藏变化计数：让行内星标的 `favorite` 绑定重新求值（isFavorite 是普通 invokable）
    property int favoritesRevision: 0
    /// 元数据列显示偏好（类型 / 大小 / 修改时间 / 搜索结果所在目录）
    property var columnPrefs: ({ type: true, size: true, modified: true, parent: true })

    signal fileActivated(string path)

    readonly property var filterPresets: [
        { id: "media+sub", label: qsTr("媒体+字幕"), shortLabel: qsTr("媒体") },
        { id: "video", label: qsTr("视频"), shortLabel: qsTr("视频") },
        { id: "audio", label: qsTr("音频"), shortLabel: qsTr("音频") },
        { id: "subtitle", label: qsTr("字幕"), shortLabel: qsTr("字幕") },
        { id: "all", label: qsTr("全部"), shortLabel: qsTr("全部") }
    ]
    readonly property var sortPresets: [
        { id: "name", label: qsTr("名称") },
        { id: "type", label: qsTr("类型") },
        { id: "size", label: qsTr("大小") },
        { id: "modified", label: qsTr("修改时间") }
    ]

    function presetIndex(presets, id) {
        for (let i = 0; i < presets.length; ++i) {
            if (presets[i].id === id)
                return i
        }
        return 0
    }

    function defaultDirectory() {
        const preferred = placesModel.defaultPath()
        if (preferred.length > 0)
            return preferred
        const locations = app.standardLocations()
        return locations.home ? locations.home : ""
    }

    function refreshFavoriteState() {
        root.currentIsFavorite = placesModel.isFavorite(listModel.directory)
    }

    function navigate(path) {
        if (!path || path.length === 0)
            return
        const wanted = app.normalizeSharePath(path)
        if (app.isNetworkPath(wanted)) {
            listModel.directory = wanted
            return
        }
        if (app.pathIsDir(wanted)) {
            listModel.directory = wanted
            return
        }
        if (app.pathExists(wanted)) {
            root.fileActivated(wanted)
            return
        }
        app.showToast(qsTr("无法访问：") + wanted)
    }

    function activatePath(path, isDir) {
        if (isDir)
            root.navigate(path)
        else
            root.fileActivated(path)
    }

    function toggleFavorite() {
        if (placesModel.isFavorite(listModel.directory))
            placesModel.removeFavorite(listModel.directory)
        else
            placesModel.addFavorite(listModel.directory)
        root.favoritesRevision++
        root.refreshFavoriteState()
    }

    function toggleRowFavorite(path, name) {
        if (placesModel.isFavorite(path))
            placesModel.removeFavorite(path)
        else
            placesModel.addFavorite(path, name)
        root.favoritesRevision++
    }

    function columnEnabled(key) {
        return root.columnPrefs[key] !== false
    }

    function setColumn(key, enabled) {
        const next = {}
        for (const k in root.columnPrefs)
            next[k] = root.columnPrefs[k]
        next[key] = enabled
        root.columnPrefs = next
        app.settings.set("files/columns", JSON.stringify(next))
    }

    function applyColumnPrefs(raw) {
        if (!raw || raw.length === 0)
            return
        try {
            const saved = JSON.parse(raw)
            if (!saved || typeof saved !== "object")
                return
            const merged = { type: true, size: true, modified: true, parent: true }
            for (const key in merged) {
                if (typeof saved[key] === "boolean")
                    merged[key] = saved[key]
            }
            root.columnPrefs = merged
        } catch (error) {
            // 坏 JSON：保持当前列
        }
    }

    function showRowMenu(path, name, isDir, sceneX, sceneY) {
        rowMenu.targetPath = path
        rowMenu.targetName = name
        rowMenu.targetIsDir = isDir
        const point = root.mapFromItem(null, sceneX, sceneY)
        rowMenu.x = Math.max(0, Math.min(point.x, root.width - rowMenu.implicitWidth))
        rowMenu.y = Math.max(0, Math.min(point.y, root.height - rowMenu.implicitHeight))
        rowMenu.open()
    }

    function openColumnsMenu(anchor) {
        const point = anchor.mapToItem(root, 0, anchor.height)
        columnsMenu.x = Math.max(0, Math.min(point.x, root.width - columnsMenu.implicitWidth))
        columnsMenu.y = point.y + 2
        columnsMenu.open()
    }

    Component.onCompleted: {
        const start = root.initialPath.length > 0 ? root.initialPath : root.defaultDirectory()
        if (start.length > 0 && listModel.directory.length === 0)
            listModel.directory = start
        root.refreshFavoriteState()

        // 元数据列偏好：缺省全开；只接受布尔值，坏 JSON 直接忽略。
        root.applyColumnPrefs(app.settings.get("files/columns", ""))
    }

    FileListModel {
        id: listModel
        directory: root.initialPath
        filterMode: app.settings.get("files/filter", "media+sub")
        sortField: app.settings.get("files/sort", "name")
        sortDescending: app.settings.get("files/sortDesc", false)
        groupRelated: app.settings.get("files/group", true)
        searchScope: app.settings.get("files/searchScope", "here")

        onFilterModeChanged: app.settings.set("files/filter", filterMode)
        onSortFieldChanged: app.settings.set("files/sort", sortField)
        onSortDescendingChanged: app.settings.set("files/sortDesc", sortDescending)
        onGroupRelatedChanged: app.settings.set("files/group", groupRelated)
        onSearchScopeChanged: app.settings.set("files/searchScope", searchScope)
    }

    FilePlacesModel {
        id: placesModel
        settings: app.settings
    }

    Connections {
        target: listModel
        function onDirectoryChanged() { root.refreshFavoriteState() }
    }

    Connections {
        target: placesModel
        function onCountChanged() {
            root.favoritesRevision++
            root.refreshFavoriteState()
        }
    }

    // 过滤 / 排序 / 聚合 / 搜索范围 / 列显示是全局偏好：另一个浏览器改了，这边跟着变。
    Connections {
        target: app.settings
        function onChanged(key, value) {
            if (key === "files/filter") {
                if (listModel.filterMode !== value)
                    listModel.filterMode = value
            } else if (key === "files/sort") {
                if (listModel.sortField !== value)
                    listModel.sortField = value
            } else if (key === "files/sortDesc") {
                if (listModel.sortDescending !== value)
                    listModel.sortDescending = value
            } else if (key === "files/group") {
                if (listModel.groupRelated !== value)
                    listModel.groupRelated = value
            } else if (key === "files/searchScope") {
                if (listModel.searchScope !== value)
                    listModel.searchScope = value
            } else if (key === "files/columns") {
                root.applyColumnPrefs(value)
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ---------- 头部：路径 + 工具栏 ----------
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: headerColumn.implicitHeight + 8
            color: Mpc.face

            ColumnLayout {
                id: headerColumn
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 4
                spacing: 4

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 4

                    ToolChip {
                        visible: root.narrow
                        text: "☰"
                        toolTip: qsTr("打开位置列表")
                        onClicked: placesOverlay.visible = true
                    }

                    PathBar {
                        Layout.fillWidth: true
                        path: listModel.directory
                        canGoUp: !listModel.atRoot
                        onNavigate: function (p) { root.navigate(p) }
                        onGoUp: listModel.goUp()
                    }

                    ToolChip {
                        visible: !root.narrow
                        text: "⟳"
                        toolTip: qsTr("刷新")
                        onClicked: listModel.refresh()
                    }

                    ToolChip {
                        id: favoriteChip
                        visible: !root.narrow
                        text: root.currentIsFavorite ? "★" : "☆"
                        active: root.currentIsFavorite
                        toolTip: root.currentIsFavorite ? qsTr("取消收藏当前目录")
                                                       : qsTr("收藏当前目录")
                        onClicked: root.toggleFavorite()
                    }

                    ToolChip {
                        id: moreChip
                        text: "⋯"
                        toolTip: qsTr("更多")
                        onClicked: {
                            const p = moreChip.mapToItem(root, 0, moreChip.height)
                            moreMenu.x = Math.max(0, Math.min(p.x, root.width - moreMenu.implicitWidth))
                            moreMenu.y = p.y + 2
                            moreMenu.open()
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 4

                    MpcComboBox {
                        id: filterBox
                        visible: !root.narrow
                        Layout.preferredWidth: 116
                        model: root.filterPresets.map(function (p) { return p.label })
                        currentIndex: root.presetIndex(root.filterPresets, listModel.filterMode)
                        onActivated: listModel.filterMode = root.filterPresets[currentIndex].id
                    }

                    MpcTextField {
                        id: searchField
                        Layout.fillWidth: true
                        Layout.minimumWidth: 56
                        placeholderText: qsTr("搜索文件名…")
                        onTextChanged: listModel.nameQuery = text
                    }

                    ToolChip {
                        text: listModel.searchScope === "recursive" ? qsTr("递归") : qsTr("本层")
                        active: listModel.searchScope === "recursive" && !listModel.networkMode
                        enabled: !listModel.networkMode
                        toolTip: listModel.networkMode
                                 ? qsTr("网络目录仅支持当前目录内搜索")
                                 : (listModel.searchScope === "recursive"
                                    ? qsTr("递归搜索子目录（点按改为仅当前目录）")
                                    : qsTr("仅搜索当前目录（点按改为递归）"))
                        onClicked: listModel.searchScope = listModel.searchScope === "recursive"
                                                         ? "here" : "recursive"
                    }

                    MpcComboBox {
                        id: sortBox
                        visible: !root.narrow
                        Layout.preferredWidth: 100
                        model: root.sortPresets.map(function (p) { return p.label })
                        currentIndex: root.presetIndex(root.sortPresets, listModel.sortField)
                        onActivated: listModel.sortField = root.sortPresets[currentIndex].id
                    }

                    ToolChip {
                        visible: !root.narrow
                        text: listModel.sortDescending ? "↓" : "↑"
                        toolTip: listModel.sortDescending ? qsTr("降序（点按切换）") : qsTr("升序（点按切换）")
                        onClicked: listModel.sortDescending = !listModel.sortDescending
                    }

                    ToolChip {
                        visible: !root.narrow
                        text: qsTr("聚合")
                        active: listModel.groupRelated
                        toolTip: qsTr("把同主干的字幕 / 音轨折叠到视频下")
                        onClicked: listModel.groupRelated = !listModel.groupRelated
                    }

                    ToolChip {
                        id: columnsChip
                        visible: !root.narrow
                        text: qsTr("列")
                        active: !(root.columnEnabled("type") && root.columnEnabled("size")
                                  && root.columnEnabled("modified") && root.columnEnabled("parent"))
                        toolTip: qsTr("选择显示的元数据列")
                        onClicked: root.openColumnsMenu(columnsChip)
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    visible: root.narrow

                    MpcComboBox {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 90
                        model: root.filterPresets.map(function (p) { return p.shortLabel })
                        currentIndex: root.presetIndex(root.filterPresets, listModel.filterMode)
                        onActivated: listModel.filterMode = root.filterPresets[currentIndex].id
                    }

                    MpcComboBox {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 84
                        model: root.sortPresets.map(function (p) { return p.label })
                        currentIndex: root.presetIndex(root.sortPresets, listModel.sortField)
                        onActivated: listModel.sortField = root.sortPresets[currentIndex].id
                    }

                    ToolChip {
                        text: listModel.sortDescending ? "↓" : "↑"
                        toolTip: listModel.sortDescending ? qsTr("降序") : qsTr("升序")
                        onClicked: listModel.sortDescending = !listModel.sortDescending
                    }

                    ToolChip {
                        text: qsTr("聚合")
                        active: listModel.groupRelated
                        toolTip: qsTr("把同主干的字幕 / 音轨折叠到视频下")
                        onClicked: listModel.groupRelated = !listModel.groupRelated
                    }
                }
            }
        }

        // ---------- 状态行 ----------
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 20
            color: Mpc.panel

            Text {
                anchors.left: parent.left
                anchors.leftMargin: 8
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                text: listModel.statusText
                color: listModel.errorText.length > 0 ? Mpc.lin("#E06C6C") : Mpc.textDim
                font.pixelSize: Mpc.fontSmallPx
                elide: Text.ElideRight
            }
        }

        // ---------- 主体 ----------
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            PlaceList {
                visible: root.wide
                Layout.preferredWidth: 200
                Layout.fillHeight: true
                model: placesModel
                currentPath: listModel.directory
                onNavigate: function (p) { root.navigate(p) }
                onAddShareRequested: shareDialog.open()
                onRemovePlace: function (path, kind) {
                    if (kind === "share")
                        placesModel.removeShare(path)
                    else if (kind === "favorite")
                        placesModel.removeFavorite(path)
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: Mpc.bg

                FileListHeader {
                    id: listHeader
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    height: 24
                    typeColumn: root.columnEnabled("type")
                    sizeColumn: root.columnEnabled("size")
                    modifiedColumn: root.columnEnabled("modified")
                    parentColumn: root.columnEnabled("parent")
                    showParent: listModel.searchScope === "recursive"
                                && listModel.nameQuery.length > 0
                    sortField: listModel.sortField
                    sortDescending: listModel.sortDescending
                    onSortRequested: function (field) {
                        if (listModel.sortField === field) {
                            listModel.sortDescending = !listModel.sortDescending
                        } else {
                            listModel.sortField = field
                            listModel.sortDescending = false
                        }
                    }
                }

                ListView {
                    id: fileList
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: listHeader.bottom
                    anchors.bottom: parent.bottom
                    clip: true
                    model: listModel
                    ScrollBar.vertical: ScrollBar {}
                    boundsBehavior: Flickable.StopAtBounds

                    delegate: FileRow {
                        width: fileList.width
                        alternate: index % 2 === 0
                        showParent: listModel.searchScope === "recursive"
                                    && listModel.nameQuery.length > 0
                        favorite: {
                            root.favoritesRevision
                            return placesModel.isFavorite(path)
                        }
                        typeColumn: root.columnEnabled("type")
                        sizeColumn: root.columnEnabled("size")
                        modifiedColumn: root.columnEnabled("modified")
                        parentColumn: root.columnEnabled("parent")
                        onActivated: root.activatePath(path, isDir)
                        onToggled: listModel.toggleGroup(groupKey)
                        onFavoriteToggled: root.toggleRowFavorite(path, name)
                        onContextRequested: function (sx, sy) {
                            root.showRowMenu(path, name, isDir, sx, sy)
                        }
                    }

                    Text {
                        anchors.centerIn: parent
                        width: Math.min(parent.width - 32, 360)
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                        visible: fileList.count === 0 && !listModel.searching
                        text: listModel.errorText.length > 0
                              ? listModel.errorText
                              : (listModel.nameQuery.length > 0
                                 ? qsTr("没有匹配的文件")
                                 : qsTr("此目录为空（或已被过滤）"))
                        color: Mpc.textDim
                        font.pixelSize: Mpc.fontPx
                    }
                }
            }
        }
    }

    // ---------- 竖屏：位置抽屉 ----------
    Rectangle {
        id: placesOverlay
        anchors.fill: parent
        z: 60
        visible: false
        color: Mpc.lin("#99000000")

        MouseArea {
            anchors.fill: parent
            onClicked: placesOverlay.visible = false
        }

        Rectangle {
            width: Math.min(300, root.width * 0.86)
            height: parent.height
            color: Mpc.panel
            border.width: 1
            border.color: Mpc.border

            MouseArea {
                anchors.fill: parent
                onClicked: {}   // 吃掉点击，避免穿透到关闭层
            }

            PlaceList {
                anchors.fill: parent
                anchors.margins: 4
                model: placesModel
                currentPath: listModel.directory
                onNavigate: function (p) {
                    placesOverlay.visible = false
                    root.navigate(p)
                }
                onAddShareRequested: {
                    placesOverlay.visible = false
                    shareDialog.open()
                }
                onRemovePlace: function (path, kind) {
                    if (kind === "share")
                        placesModel.removeShare(path)
                    else if (kind === "favorite")
                        placesModel.removeFavorite(path)
                }
            }
        }
    }

    // ---------- 行右键菜单 ----------
    MpcMenu {
        id: rowMenu

        property string targetPath: ""
        property string targetName: ""
        property bool targetIsDir: false

        MpcMenuItem {
            text: qsTr("播放")
            visible: !rowMenu.targetIsDir
            onTriggered: root.fileActivated(rowMenu.targetPath)
        }
        MpcMenuItem {
            text: qsTr("打开目录")
            visible: rowMenu.targetIsDir
            onTriggered: root.navigate(rowMenu.targetPath)
        }
        MpcMenuItem {
            text: qsTr("打开所在目录")
            visible: !rowMenu.targetIsDir
            onTriggered: root.navigate(app.parentPath(rowMenu.targetPath))
        }
        MpcMenuSeparator {}
        MpcMenuItem {
            id: favoriteAction
            text: qsTr("收藏")
            onTriggered: {
                if (placesModel.isFavorite(rowMenu.targetPath))
                    placesModel.removeFavorite(rowMenu.targetPath)
                else
                    placesModel.addFavorite(rowMenu.targetPath, rowMenu.targetName)
                root.favoritesRevision++
            }
        }

        onAboutToShow: favoriteAction.text =
            placesModel.isFavorite(rowMenu.targetPath) ? qsTr("取消收藏") : qsTr("收藏")
    }

    // ---------- 头部「更多」菜单 / 系统文件选择器 ----------
    MpcMenu {
        id: moreMenu

        MpcMenuItem {
            text: qsTr("刷新")
            onTriggered: listModel.refresh()
        }
        MpcMenuItem {
            text: root.currentIsFavorite ? qsTr("取消收藏当前目录") : qsTr("收藏当前目录")
            onTriggered: root.toggleFavorite()
        }
        MpcMenuItem {
            text: qsTr("列显示…")
            onTriggered: root.openColumnsMenu(moreChip)
        }
        MpcMenuSeparator {}
        MpcMenuItem {
            text: qsTr("选择文件夹…")
            onTriggered: folderPicker.open()
        }
        MpcMenuItem {
            text: qsTr("选择文件…")
            onTriggered: filePicker.open()
        }
        MpcMenuSeparator {}
        MpcMenuItem {
            text: qsTr("展开全部组")
            enabled: listModel.hasGroups
            onTriggered: listModel.setAllGroupsExpanded(true)
        }
        MpcMenuItem {
            text: qsTr("收起全部组")
            enabled: listModel.hasGroups
            onTriggered: listModel.setAllGroupsExpanded(false)
        }
        MpcMenuSeparator {}
        MpcMenuItem {
            text: qsTr("添加网络位置…")
            onTriggered: shareDialog.open()
        }
    }

    MpcMenu {
        id: columnsMenu

        onAboutToShow: {
            columnsType.checked = root.columnEnabled("type")
            columnsSize.checked = root.columnEnabled("size")
            columnsModified.checked = root.columnEnabled("modified")
            columnsParent.checked = root.columnEnabled("parent")
        }

        MpcMenuItem {
            id: columnsType
            text: qsTr("类型")
            checkable: true
            onTriggered: root.setColumn("type", !root.columnEnabled("type"))
        }
        MpcMenuItem {
            id: columnsSize
            text: qsTr("大小")
            checkable: true
            onTriggered: root.setColumn("size", !root.columnEnabled("size"))
        }
        MpcMenuItem {
            id: columnsModified
            text: qsTr("修改时间")
            checkable: true
            onTriggered: root.setColumn("modified", !root.columnEnabled("modified"))
        }
        MpcMenuSeparator {}
        MpcMenuItem {
            id: columnsParent
            text: qsTr("所在目录（搜索结果）")
            checkable: true
            onTriggered: root.setColumn("parent", !root.columnEnabled("parent"))
        }
    }

    FolderDialog {
        id: folderPicker
        title: qsTr("选择文件夹")
        currentFolder: listModel.directory.length > 0 ? app.pathToUrl(listModel.directory) : ""
        onAccepted: root.navigate(app.localPath(selectedFolder))
    }

    FileDialog {
        id: filePicker
        title: qsTr("选择文件")
        fileMode: FileDialog.OpenFile
        currentFolder: listModel.directory.length > 0 ? app.pathToUrl(listModel.directory) : ""
        nameFilters: [
            qsTr("媒体与字幕") + " (*.mp4 *.mkv *.webm *.mov *.avi *.wmv *.ts *.m2ts *.mts "
                + "*.flv *.m4v *.mpg *.mpeg *.ogv *.3gp *.mp3 *.flac *.aac *.m4a *.opus "
                + "*.wav *.ogg *.wma *.ape *.ass *.ssa *.srt *.sub *.idx *.sup *.vtt *.smi)",
            qsTr("所有文件") + " (*)"
        ]
        onAccepted: root.fileActivated(app.localPath(selectedFile))
    }

    // ---------- 添加网络位置（窗口内 Popup，不创建子窗口） ----------
    Popup {
        id: shareDialog
        anchors.centerIn: root
        width: Math.min(460, root.width - 24)
        height: 260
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
                    placeholderText: "smb://nas/media、smb1://old-nas/share、sftp://host/path"
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Text {
                    text: qsTr("用户")
                    color: Mpc.textDim
                    font.pixelSize: Mpc.fontPx
                    width: 36
                }
                MpcTextField {
                    id: shareUser
                    Layout.fillWidth: true
                    placeholderText: qsTr("用户名（可空 = 访客）")
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Text {
                    text: qsTr("密码")
                    color: Mpc.textDim
                    font.pixelSize: Mpc.fontPx
                    width: 36
                }
                MpcTextField {
                    id: sharePassword
                    Layout.fillWidth: true
                    echoMode: TextInput.Password
                    placeholderText: qsTr("仅保存在内存，不写盘")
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
                        const path = sharePath.text.trim()
                        if (!app.setNetworkCredentials(path, shareUser.text, sharePassword.text))
                            app.showToast(qsTr("网络地址无效（需要 scheme://host/share）"))
                        placesModel.addShare(shareName.text, path)
                        shareName.text = ""
                        sharePath.text = ""
                        shareUser.text = ""
                        sharePassword.text = ""
                        shareDialog.close()
                    }
                }
            }
        }
    }
}
