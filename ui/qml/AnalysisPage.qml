import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs

ColumnLayout {
    id: page
    required property color surface
    required property color outline
    required property color ink
    required property color muted
    required property color accent
    required property bool dark
    property string initialPath: ""
    property string selectedFile: ""
    spacing: 12
    onInitialPathChanged: if (!scanModel.busy && initialPath.length) pathInput.text = initialPath

    component PrimaryButton: Button {
        id: primary
        property bool secondary: false
        implicitHeight: 36
        leftPadding: 14; rightPadding: 14
        contentItem: Text {
            text: primary.text
            color: !primary.enabled ? page.muted : primary.secondary ? page.ink : "white"
            font.pixelSize: 13; font.weight: Font.DemiBold
            horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: 6
            color: !primary.enabled ? page.outline : primary.secondary ? page.surface
                : primary.down ? "#1d4ed8" : primary.hovered ? "#3977e9" : "#2563eb"
            border.color: primary.secondary ? (primary.activeFocus ? page.accent : page.outline) : "transparent"
        }
    }
    component Metric: ColumnLayout {
        id: metric
        property string heading
        property string value
        Layout.fillWidth: true
        spacing: 3
        Text { text: metric.heading; color: page.muted; font.pixelSize: 12; Layout.fillWidth: true; elide: Text.ElideRight }
        Text { text: metric.value; color: page.ink; font.pixelSize: 18; font.weight: Font.DemiBold; Layout.fillWidth: true; elide: Text.ElideRight }
    }

    Text { text: "空间分析"; color: page.ink; font.pixelSize: 28; font.weight: Font.DemiBold }
    RowLayout {
        Layout.fillWidth: true
        TextField {
            id: pathInput
            Layout.fillWidth: true
            implicitHeight: 37
            text: page.initialPath
            placeholderText: "输入本地磁盘或目录路径"
            color: page.ink; placeholderTextColor: page.muted
            selectByMouse: true
            enabled: !scanModel.busy
            background: Rectangle { color: page.surface; radius: 6; border.color: pathInput.activeFocus ? page.accent : page.outline }
            onAccepted: if (!scanModel.busy) scanModel.startScan(text)
        }
        PrimaryButton { text: "选择目录"; secondary: true; enabled: !scanModel.busy; onClicked: folderDialog.open() }
        PrimaryButton {
            text: scanModel.busy ? "取消扫描" : "开始扫描"
            enabled: scanModel.busy || pathInput.text.trim().length > 0
            onClicked: {
                page.selectedFile = ""
                if (scanModel.busy) scanModel.cancel()
                else scanModel.startScan(pathInput.text)
            }
        }
    }
    FolderDialog {
        id: folderDialog
        title: "选择需要分析的目录"
        onAccepted: {
            page.selectedFile = ""
            scanModel.startFolder(selectedFolder)
            pathInput.text = scanModel.rootPath
        }
    }
    Rectangle {
        Layout.fillWidth: true; implicitHeight: 78; radius: 9
        color: page.surface; border.color: page.outline
        RowLayout {
            anchors.fill: parent; anchors.margins: 13; spacing: 12
            Metric { heading: "已分析逻辑大小"; value: scanModel.bytesText }
            Metric { heading: "已知分配空间"; value: scanModel.allocatedText }
            Metric { heading: "文件"; value: scanModel.filesText }
            Metric { heading: "目录"; value: scanModel.directoriesText }
            Metric { heading: "耗时"; value: scanModel.elapsedText }
        }
    }
    RowLayout {
        Layout.fillWidth: true
        BusyIndicator { running: scanModel.busy; visible: running; implicitWidth: 22; implicitHeight: 22 }
        Text { text: scanModel.status; color: page.ink; font.pixelSize: 12; Layout.fillWidth: true; elide: Text.ElideRight }
        Button {
            text: scanModel.issuesText
            enabled: scanModel.issueDetails.length > 0
            visible: scanModel.issuesText !== "—"
            onClicked: issuesDialog.open()
            contentItem: Text { text: parent.text; color: page.muted; font.pixelSize: 11; verticalAlignment: Text.AlignVCenter }
            background: Rectangle { color: "transparent"; border.color: parent.enabled ? page.outline : "transparent"; radius: 5 }
        }
    }
    Dialog {
        id: issuesDialog
        title: "扫描错误样本（最多 24 项）"
        modal: true
        anchors.centerIn: Overlay.overlay
        width: Math.min(page.width, 640)
        height: Math.min(page.height, 360)
        standardButtons: Dialog.Close
        ScrollView {
            anchors.fill: parent
            TextArea { text: scanModel.issueDetails.join("\n\n"); readOnly: true; wrapMode: Text.Wrap; selectByMouse: true }
        }
    }
    RowLayout {
        Layout.fillWidth: true
        PrimaryButton { text: "↑ 上一级"; secondary: true; enabled: scanModel.canUp; onClicked: { page.selectedFile = ""; scanModel.up() } }
        Text {
            text: scanModel.largest ? "全局最大的 100 个文件" : (scanModel.currentPath || "尚未扫描")
            color: page.ink; font.pixelSize: 13; font.weight: Font.DemiBold
            elide: Text.ElideMiddle; Layout.fillWidth: true
        }
        PrimaryButton {
            text: scanModel.allocatedMode ? "按逻辑大小" : "按分配空间"
            secondary: true; enabled: scanModel.hasResults && scanModel.canAllocated && !scanModel.busy
            onClicked: { page.selectedFile = ""; scanModel.setAllocatedMode(!scanModel.allocatedMode) }
        }
        PrimaryButton {
            text: scanModel.largest ? "返回目录" : "大文件"
            secondary: true; enabled: scanModel.hasResults && !scanModel.busy
            onClicked: { page.selectedFile = ""; scanModel.showLargest(!scanModel.largest) }
        }
    }
    Rectangle {
        Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 88
        radius: 9; color: page.surface; border.color: page.outline; clip: true
        ColumnLayout {
            anchors.fill: parent; anchors.margins: 7; spacing: 2
            RowLayout {
                Layout.fillWidth: true; Layout.leftMargin: 9; Layout.rightMargin: 13
                Text { text: "名称"; color: page.muted; font.pixelSize: 12; Layout.fillWidth: true }
                Text { text: "占比"; color: page.muted; font.pixelSize: 12; Layout.preferredWidth: 90; horizontalAlignment: Text.AlignRight }
                Text { text: scanModel.allocatedMode ? "已知分配 ↓" : "逻辑大小 ↓"; color: page.muted; font.pixelSize: 12; Layout.preferredWidth: 110; horizontalAlignment: Text.AlignRight }
            }
            Rectangle { height: 1; color: page.outline; Layout.fillWidth: true }
            ListView {
                id: entries
                model: scanModel
                Layout.fillWidth: true; Layout.fillHeight: true
                clip: true; reuseItems: true
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                delegate: Rectangle {
                    id: row
                    required property var nodeId
                    required property string entryName
                    required property bool isDirectory
                    required property string entrySize
                    required property real entryRatio
                    required property string entryPath
                    required property string entryNote
                    width: Math.max(0, entries.width - 9)
                    height: scanModel.largest ? 51 : 36; radius: 5
                    color: hover.hovered || activeFocus ? (page.dark ? "#303746" : "#eaf1fc") : "transparent"
                    activeFocusOnTab: true
                    HoverHandler { id: hover }
                    RowLayout {
                        anchors.fill: parent; anchors.leftMargin: 9; anchors.rightMargin: 9; spacing: 8
                        Rectangle {
                            width: 23; height: 20; radius: 4
                            color: row.isDirectory ? "#f2c66c" : (page.dark ? "#475569" : "#dce5f3")
                            Text { anchors.centerIn: parent; text: row.isDirectory ? "▸" : "–"; color: row.isDirectory ? "#80560e" : page.muted; font.pixelSize: 13 }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 2
                            Text { text: row.entryName; color: page.ink; font.pixelSize: 13; elide: Text.ElideRight; Layout.fillWidth: true }
                            Text { visible: scanModel.largest; text: row.entryPath; color: page.muted; font.pixelSize: 10; elide: Text.ElideMiddle; Layout.fillWidth: true }
                        }
                        Rectangle {
                            width: 50; height: 5; radius: 2; color: page.outline
                            Rectangle { height: parent.height; radius: 2; width: parent.width * Math.min(1, row.entryRatio); color: page.accent }
                        }
                        Text { text: (row.entryRatio * 100).toFixed(1) + "%"; color: page.muted; font.pixelSize: 11; Layout.preferredWidth: 45; horizontalAlignment: Text.AlignRight }
                        Text { text: row.entrySize; color: page.ink; font.pixelSize: 13; Layout.preferredWidth: 110; horizontalAlignment: Text.AlignRight }
                    }
                    TapHandler { onTapped: {
                        row.forceActiveFocus()
                        if (row.isDirectory) { page.selectedFile = ""; scanModel.openNode(row.nodeId) }
                        else page.selectedFile = row.entryPath
                    } }
                    Keys.onReturnPressed: if (row.isDirectory) scanModel.openNode(row.nodeId); else page.selectedFile = row.entryPath
                    ToolTip.visible: hover.hovered
                    ToolTip.delay: 800
                    ToolTip.text: entryPath + "\n" + entryNote
                }
                Text {
                    anchors.centerIn: parent
                    visible: entries.count === 0
                    text: scanModel.busy ? "扫描进行中…" : scanModel.hasResults ? "该目录没有可显示的项目" : "选择目录开始只读扫描"
                    color: page.muted; font.pixelSize: 14
                }
            }
        }
    }
    Text {
        visible: page.selectedFile.length > 0
        text: page.selectedFile; color: page.muted; font.pixelSize: 11
        Layout.fillWidth: true; elide: Text.ElideMiddle
    }
    Rectangle {
        id: map
        visible: scanModel.treemap.length > 0 && !scanModel.largest
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(166, page.height * 0.25)
        radius: 7; color: page.surface; clip: true; border.color: page.outline
        property var colors: ["#2563eb", "#0e7490", "#64748b", "#7c3aed", "#0d9488", "#b45309"]
        Repeater {
            model: scanModel.treemap
            delegate: Rectangle {
                id: tile
                required property var modelData
                x: modelData.x * map.width + 1
                y: modelData.y * map.height + 1
                width: Math.max(0, modelData.w * map.width - 2)
                height: Math.max(0, modelData.h * map.height - 2)
                radius: 3; clip: true; color: map.colors[modelData.colorIndex]
                opacity: mapHover.hovered ? 0.84 : 1
                Column {
                    anchors.fill: parent; anchors.margins: 6; spacing: 2
                    Text { visible: tile.width > 60 && tile.height > 27; width: parent.width; text: tile.modelData.name; color: "white"; font.pixelSize: 11; elide: Text.ElideRight }
                    Text { visible: tile.width > 72 && tile.height > 43; text: tile.modelData.size; color: "white"; font.pixelSize: 10 }
                }
                HoverHandler { id: mapHover }
                ToolTip.visible: mapHover.hovered && tile.width > 0 && tile.height > 0
                ToolTip.text: modelData.name + " · " + modelData.size
                TapHandler { onTapped: if (tile.modelData.directory) scanModel.openNode(tile.modelData.nodeId) }
            }
        }
    }
    Text {
        text: scanModel.allocationSummary
        color: page.muted; font.pixelSize: 11; Layout.fillWidth: true; elide: Text.ElideRight
    }
    Text {
        text: scanModel.allocatedMode ? "仅展示已知且去重的文件分配空间 · 未知项目不计入占比 · 不等于可释放空间" :
               "逻辑大小按路径计数 · 已知分配按文件 ID 去重 · 跳过重解析点 · 不等于可释放空间"
        color: page.muted; font.pixelSize: 11; Layout.fillWidth: true; elide: Text.ElideRight
    }
}
