import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtCore

ApplicationWindow {
    id: window
    visible: true
    width: 1200
    height: 780
    minimumWidth: 900
    minimumHeight: 600
    title: "DiskMan"
    property bool dark: settings.darkMode
    property bool overview: true
    property bool analysisMode: false
    property bool cleanupMode: false
    function analyze(path) {
        selectedRoot = path
        analysisMode = true
        cleanupMode = false
    }
    property string selectedRoot: ""
    property var selected: {
        let revision = volumeModel.revision
        return volumeModel.details(selectedRoot)
    }
    property color canvas: dark ? "#181b21" : "#f4f6fa"
    property color surface: dark ? "#242830" : "#ffffff"
    property color rail: dark ? "#1d2128" : "#edf0f5"
    property color outline: dark ? "#353b46" : "#e0e5ee"
    property color ink: dark ? "#f2f4f8" : "#172134"
    property color muted: dark ? "#a8b2c2" : "#66748a"
    property color accent: dark ? "#74a7ff" : "#2563eb"
    color: canvas
    font.family: "Segoe UI"
    Settings { id: settings; category: "Appearance"; property bool darkMode: false }

    component NavItem: Button {
        id: nav
        property bool active: false
        Layout.fillWidth: true
        implicitHeight: 43
        contentItem: Text {
            text: nav.text
            color: nav.active ? window.accent : window.ink
            font.pixelSize: 14
            font.weight: nav.active ? Font.DemiBold : Font.Normal
            verticalAlignment: Text.AlignVCenter
            leftPadding: 12
        }
        background: Rectangle {
            radius: 7
            color: nav.active ? (window.dark ? "#293b58" : "#dce9ff")
                : nav.hovered || nav.activeFocus ? (window.dark ? "#2b303a" : "#e2e7ef") : "transparent"
        }
    }
    component ActionButton: Button {
        id: action
        implicitHeight: 38
        leftPadding: 16
        rightPadding: 16
        contentItem: Text {
            text: action.text
            color: action.enabled ? "#ffffff" : window.muted
            font.pixelSize: 13
            font.weight: Font.DemiBold
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: 7
            color: !action.enabled ? window.outline : action.down ? "#1d4ed8"
                 : action.hovered || action.activeFocus ? "#3977e9" : "#2563eb"
        }
    }
    component Meter: Rectangle {
        property real ratio: 0
        implicitHeight: 9
        radius: 4
        color: window.outline
        Rectangle {
            width: parent.width * Math.max(0, Math.min(1, parent.ratio))
            height: parent.height
            radius: parent.radius
            color: parent.ratio > 0.9 ? "#dc2626" : parent.ratio > 0.8 ? "#d97706" : window.accent
        }
    }
    component Stat: ColumnLayout {
        property string caption
        property string value
        spacing: 4
        Text { text: parent.caption; color: window.muted; font.pixelSize: 12 }
        Text { text: parent.value; color: window.ink; font.pixelSize: 19; font.weight: Font.DemiBold }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0
        Rectangle {
            Layout.preferredWidth: 205
            Layout.fillHeight: true
            color: window.rail
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 7
                RowLayout {
                    Layout.bottomMargin: 22
                    spacing: 10
                    Rectangle {
                        width: 37; height: 37; radius: 9; color: "#2563eb"
                        Text { anchors.centerIn: parent; text: "D"; color: "white"; font.pixelSize: 21; font.bold: true }
                    }
                    Text { text: "DiskMan"; color: window.ink; font.pixelSize: 21; font.weight: Font.DemiBold }
                }
                NavItem { text: "磁盘概览"; active: window.overview && !window.analysisMode && !window.cleanupMode; onClicked: { window.cleanupMode = false; window.analysisMode = false; window.overview = true } }
                NavItem {
                    text: "卷详情"; active: !window.overview && !window.analysisMode && !window.cleanupMode
                    onClicked: {
                        if (window.selectedRoot === "" && volumeList.currentItem)
                            window.selectedRoot = volumeList.currentItem.rootPath
                        window.overview = false
                        window.analysisMode = false
                        window.cleanupMode = false
                    }
                }
                NavItem {
                    text: "空间分析"; active: window.analysisMode && !window.cleanupMode
                    onClicked: {
                        if (window.selectedRoot === "" && volumeList.currentItem)
                            window.selectedRoot = volumeList.currentItem.rootPath
                        window.analysisMode = true
                        window.cleanupMode = false
                    }
                }
                NavItem {
                    text: "磁盘清理"; active: window.cleanupMode
                    onClicked: { window.analysisMode = false; window.cleanupMode = true }
                }
                Item { Layout.fillHeight: true }
                NavItem {
                    text: window.dark ? "切换浅色模式" : "切换深色模式"
                    onClicked: settings.darkMode = !settings.darkMode
                }
                Text { text: "DiskMan " + Qt.application.version; color: window.muted; font.pixelSize: 11; Layout.leftMargin: 12 }
            }
        }
        ColumnLayout {
            visible: !window.analysisMode && !window.cleanupMode
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: 27
            spacing: 17
            RowLayout {
                Layout.fillWidth: true
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    Text { text: window.overview ? "磁盘概览" : "卷详情"; color: window.ink; font.pixelSize: 28; font.weight: Font.DemiBold }
                    Text { text: "本地存储 · 实时容量"; color: window.muted; font.pixelSize: 13 }
                }
                ActionButton {
                    text: volumeModel.busy ? "正在读取…" : "刷新磁盘"
                    enabled: !volumeModel.busy
                    onClicked: volumeModel.refresh()
                }
            }
            Rectangle {
                visible: volumeModel.error.length > 0
                Layout.fillWidth: true
                implicitHeight: errorText.implicitHeight + 22
                radius: 8; color: window.surface; border.color: "#d97706"
                Text {
                    id: errorText
                    anchors.fill: parent; anchors.margins: 11
                    text: "读取失败：" + volumeModel.error
                    color: window.ink; wrapMode: Text.Wrap
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 18
                ColumnLayout {
                    visible: window.overview
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Text {
                        text: "本地磁盘  ·  " + volumeModel.count
                        color: window.muted; font.pixelSize: 14; font.weight: Font.DemiBold
                    }
                    ListView {
                        id: volumeList
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        model: volumeModel
                        currentIndex: count > 0 ? 0 : -1
                        spacing: 12; clip: true
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                        delegate: Rectangle {
                            id: driveCard
                            required property string rootPath
                            required property string volumeLabel
                            required property string fileSystem
                            required property string driveKind
                            required property bool available
                            required property string usedText
                            required property string totalText
                            required property string freeText
                            required property real usage
                            required property string volumeStatus
                            width: Math.max(0, volumeList.width - 8)
                            height: 156; radius: 10; activeFocusOnTab: true
                            color: window.surface
                            border.width: window.selectedRoot === rootPath ? 2 : 1
                            border.color: window.selectedRoot === rootPath || activeFocus ? window.accent : window.outline
                            ColumnLayout {
                                anchors.fill: parent; anchors.margins: 16; spacing: 9
                                RowLayout {
                                    Layout.fillWidth: true
                                    Rectangle {
                                        width: 40; height: 40; radius: 8
                                        color: window.dark ? "#293b58" : "#e8f0ff"
                                        Text { anchors.centerIn: parent; text: driveCard.rootPath.slice(0, 2); font.pixelSize: 16; font.bold: true; color: window.accent }
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true; spacing: 3
                                        Text { text: driveCard.volumeLabel; color: window.ink; font.pixelSize: 16; font.weight: Font.DemiBold; elide: Text.ElideRight; Layout.fillWidth: true }
                                        Text { text: driveCard.fileSystem + " · " + driveCard.driveKind; color: window.muted; font.pixelSize: 12 }
                                    }
                                    Text { text: driveCard.available ? Math.round(driveCard.usage * 100) + "%" : "—"; color: window.ink; font.pixelSize: 21; font.weight: Font.DemiBold }
                                }
                                Meter { Layout.fillWidth: true; ratio: driveCard.usage; visible: driveCard.available }
                                RowLayout {
                                    visible: driveCard.available
                                    Layout.fillWidth: true
                                    Text { text: "已用 " + driveCard.usedText; color: window.muted; font.pixelSize: 12 }
                                    Item { Layout.fillWidth: true }
                                    Text { text: "可用 " + driveCard.freeText + " / " + driveCard.totalText; color: window.muted; font.pixelSize: 12 }
                                }
                                Text { visible: !driveCard.available; text: driveCard.volumeStatus; color: "#d97706"; font.pixelSize: 12 }
                            }
                            TapHandler { onTapped: { driveCard.forceActiveFocus(); window.selectedRoot = driveCard.rootPath } }
                            Keys.onReturnPressed: window.selectedRoot = driveCard.rootPath
                        }
                    }
                    Text {
                        visible: volumeModel.count === 0 && !volumeModel.busy
                        text: "未发现可显示的本地磁盘"
                        color: window.muted; font.pixelSize: 14
                    }
                }
                Rectangle {
                    Layout.preferredWidth: window.overview ? 290 : -1
                    Layout.fillWidth: !window.overview
                    Layout.fillHeight: true
                    radius: 10; color: window.surface; border.color: window.outline
                    ColumnLayout {
                        anchors.fill: parent; anchors.margins: 20; spacing: 14
                        Text { text: "磁盘详情"; color: window.ink; font.pixelSize: 18; font.weight: Font.DemiBold }
                        Text {
                            visible: !window.selected.rootPath
                            text: "在磁盘概览中选择一个磁盘。"
                            color: window.muted; wrapMode: Text.Wrap; Layout.fillWidth: true
                        }
                        ColumnLayout {
                            visible: !!window.selected.rootPath
                            Layout.fillWidth: true
                            spacing: 16
                            Text { text: (window.selected.volumeLabel || "") + " (" + (window.selected.rootPath || "") + ")"; color: window.ink; font.pixelSize: 20; font.bold: true; Layout.fillWidth: true; wrapMode: Text.Wrap }
                            Text { text: window.selected.volumeStatus || ""; color: window.muted; font.pixelSize: 12 }
                            Meter { Layout.fillWidth: true; ratio: window.selected.usage || 0; visible: !!window.selected.available }
                            Stat { caption: "文件系统"; value: window.selected.fileSystem || "—" }
                            Stat { caption: "可见总容量"; value: window.selected.totalText || "—" }
                            Stat { caption: "已用容量"; value: window.selected.usedText || "—" }
                            Stat { caption: "当前用户可用"; value: window.selected.freeText || "—" }
                            Stat { caption: "卷剩余空间"; value: window.selected.volumeFreeText || "—" }
                            ActionButton {
                                text: "分析此磁盘"
                                enabled: !!window.selected.available
                                onClicked: window.analyze(window.selectedRoot)
                            }
                            Text {
                                text: "容量以 Windows 返回的数据为准；磁盘配额可能影响当前用户可见容量。"
                                color: window.muted; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true
                            }
                        }
                        Item { Layout.fillHeight: true }
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                BusyIndicator { running: volumeModel.busy; visible: running; implicitWidth: 20; implicitHeight: 20 }
                Text { text: volumeModel.busy ? "正在读取本地磁盘" : "只读模式 · 不修改文件"; color: window.muted; font.pixelSize: 12 }
                Item { Layout.fillWidth: true }
                Text { text: "本地卷 · 不包含网络盘"; color: window.muted; font.pixelSize: 12 }
            }
        }
        AnalysisPage {
            visible: window.analysisMode && !window.cleanupMode
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: 23
            initialPath: window.selectedRoot
            dark: window.dark
            surface: window.surface
            outline: window.outline
            ink: window.ink
            muted: window.muted
            accent: window.accent
        }
        CleanupPage {
            visible: window.cleanupMode
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: 23
            dark: window.dark
            surface: window.surface
            outline: window.outline
            ink: window.ink
            muted: window.muted
            accent: window.accent
        }
    }
}

