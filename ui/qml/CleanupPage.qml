import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: page
    required property color surface
    required property color outline
    required property color ink
    required property color muted
    required property color accent
    required property bool dark
    spacing: 12
    component Action: Button {
        id: action
        property bool primary: false
        implicitHeight: 37
        leftPadding: 14; rightPadding: 14
        contentItem: Text {
            text: action.text; font.pixelSize: 13; font.weight: Font.DemiBold
            color: !action.enabled ? page.muted : action.primary ? "white" : page.ink
            horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: 7
            color: !action.enabled ? page.outline : action.primary ? (action.down ? "#1d4ed8" : "#2563eb") : page.surface
            border.color: action.primary ? "transparent" : page.outline
        }
    }
    RowLayout {
        Layout.fillWidth: true
        ColumnLayout {
            Text { text: "磁盘清理"; color: page.ink; font.pixelSize: 28; font.weight: Font.DemiBold }
            Text { text: "分类扫描 · 独立确认 · 安全校验"; color: page.muted; font.pixelSize: 13 }
        }
        Item { Layout.fillWidth: true }
        Action { text: "清理记录"; onClicked: historyDialog.open() }
        Action {
            text: cleanupModel.busy ? "停止" : "扫描垃圾"; primary: true
            onClicked: if (cleanupModel.busy) cleanupModel.cancel(); else cleanupModel.scan()
        }
    }
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: 94; radius: 9; color: page.surface; border.color: page.outline
        RowLayout {
            anchors.fill: parent; anchors.margins: 15; spacing: 14
            ColumnLayout {
                spacing: 3
                Text { text: "已选文件分配空间"; color: page.muted; font.pixelSize: 12 }
                Text { text: cleanupModel.selectedBytes; color: page.ink; font.pixelSize: 25; font.weight: Font.DemiBold }
                Text { text: cleanupModel.selectedCount + " 项 · 不等于实际释放空间"; color: page.muted; font.pixelSize: 11 }
            }
            Item { Layout.fillWidth: true }
            Action {
                text: "确认清理"; primary: true
                enabled: cleanupModel.ready && cleanupModel.selectedCount > 0 && !cleanupModel.busy
                onClicked: confirmDialog.open()
            }
        }
    }
    RowLayout {
        Layout.fillWidth: true
        BusyIndicator { visible: running; running: cleanupModel.busy; implicitWidth: 22; implicitHeight: 22 }
        Text { text: cleanupModel.status; color: page.ink; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }
        Action { text: "执行详情"; visible: cleanupModel.reportNotes.length > 0; onClicked: reportDialog.open() }
    }
    Text { text: cleanupModel.totalText; color: page.muted; font.pixelSize: 12; Layout.fillWidth: true; elide: Text.ElideRight }
    RowLayout {
        Layout.fillHeight: true; Layout.fillWidth: true; spacing: 12
        ColumnLayout {
            Layout.fillHeight: true; Layout.fillWidth: true
            Layout.preferredWidth: 420; spacing: 7
            Text { text: "清理分类"; color: page.ink; font.pixelSize: 15; font.weight: Font.DemiBold }
            ListView {
                id: groups
                Layout.fillWidth: true; Layout.fillHeight: true
                model: cleanupModel; clip: true; spacing: 8
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                delegate: Rectangle {
                    id: group
                    required property int index
                    required property string ruleTitle
                    required property string ruleDescription
                    required property string rulePath
                    required property string riskText
                    required property string fileCount
                    required property string estimatedBytes
                    required property bool checked
                    required property bool canSelect
                    required property string ruleState
                    width: Math.max(0, groups.width - 6)
                    height: 116; radius: 8; color: page.surface
                    border.color: cleanupModel.previewIndex === index ? page.accent : page.outline
                    ColumnLayout {
                        anchors.fill: parent; anchors.margins: 9; spacing: 3
                        RowLayout {
                            Layout.fillWidth: true
                            CheckBox {
                                checked: group.checked; enabled: group.canSelect
                                onToggled: cleanupModel.setSelected(group.index, checked)
                                Accessible.name: group.ruleTitle
                            }
                            ColumnLayout {
                                Layout.fillWidth: true; spacing: 2
                                Text { text: group.ruleTitle; color: page.ink; font.pixelSize: 14; font.weight: Font.DemiBold; Layout.fillWidth: true; elide: Text.ElideRight }
                                Text { text: group.riskText; color: "#b7791f"; font.pixelSize: 11 }
                            }
                            ColumnLayout {
                                spacing: 2
                                Text { text: group.estimatedBytes; color: page.ink; font.pixelSize: 15; font.weight: Font.DemiBold; Layout.alignment: Qt.AlignRight }
                                Text { text: group.fileCount; color: page.muted; font.pixelSize: 11; Layout.alignment: Qt.AlignRight }
                            }
                        }
                        Text { text: group.ruleDescription; color: page.muted; font.pixelSize: 11; Layout.fillWidth: true; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight }
                        RowLayout {
                            Layout.fillWidth: true
                            Text { text: group.ruleState; color: page.muted; font.pixelSize: 10; Layout.fillWidth: true; elide: Text.ElideRight }
                            Button {
                                text: "预览文件"; flat: true
                                onClicked: cleanupModel.selectPreview(group.index)
                                implicitHeight: 26
                                contentItem: Text { text: parent.text; color: page.accent; font.pixelSize: 12; font.weight: Font.DemiBold; verticalAlignment: Text.AlignVCenter }
                                background: Rectangle { radius: 4; color: parent.hovered ? page.outline : "transparent" }
                            }
                        }
                        ToolTip.visible: groupHover.hovered; ToolTip.delay: 800; ToolTip.text: group.rulePath
                        HoverHandler { id: groupHover }
                    }
                }
            }
        }
        ColumnLayout {
            Layout.fillHeight: true; Layout.fillWidth: true; Layout.preferredWidth: 300; spacing: 7
            Text { text: "文件预览"; color: page.ink; font.pixelSize: 15; font.weight: Font.DemiBold }
            Rectangle {
                Layout.fillHeight: true; Layout.fillWidth: true; radius: 8; color: page.surface; border.color: page.outline; clip: true
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 12; spacing: 7
                    Text {
                        text: cleanupModel.previewTitle + " · " + cleanupModel.preview.length + " 项"
                        color: page.ink; font.pixelSize: 13; font.weight: Font.DemiBold; Layout.fillWidth: true; elide: Text.ElideRight
                    }
                    Text {
                        text: cleanupModel.previewRoot
                        color: page.muted; font.pixelSize: 11; Layout.fillWidth: true; elide: Text.ElideMiddle
                        HoverHandler { id: previewRootHover }
                        ToolTip.visible: previewRootHover.hovered; ToolTip.text: cleanupModel.previewRoot
                    }
                    Text { text: "相对路径 / 文件分配大小"; color: page.muted; font.pixelSize: 11 }
                    Rectangle { Layout.fillWidth: true; height: 1; color: page.outline }
                    ListView {
                        id: files
                        Layout.fillHeight: true; Layout.fillWidth: true
                        model: cleanupModel.preview; clip: true; reuseItems: true
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                        delegate: Rectangle {
                            required property var modelData
                            width: Math.max(0,files.width - 8); height: 39; radius: 4
                            color: fileHover.hovered ? page.outline : "transparent"
                            RowLayout {
                                anchors.fill: parent; anchors.margins: 5; spacing: 7
                                Text { text: modelData.path; color: page.ink; font.pixelSize: 12; Layout.fillWidth: true; elide: Text.ElideMiddle }
                                Text { text: modelData.size; color: page.muted; font.pixelSize: 12 }
                            }
                            HoverHandler { id: fileHover }
                            ToolTip.visible: fileHover.hovered; ToolTip.delay: 750
                            ToolTip.text: modelData.path + "\n逻辑大小：" + modelData.logical
                        }
                        Text {
                            anchors.centerIn: parent
                            width: parent.width - 16
                            visible: files.count === 0
                            text: cleanupModel.busy ? "扫描或清理进行中…" : "此分类暂无可预览的候选文件"
                            horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; color: page.muted; font.pixelSize: 13
                        }
                    }
                }
            }
        }
    }
    Text {
        text: "所有分类默认不勾选。清理为永久删除，仅限本次清单中的固定规则文件；不删除目录，不强制解锁。"
        color: page.muted; font.pixelSize: 11; wrapMode: Text.Wrap; Layout.fillWidth: true
    }
    Dialog {
        id: confirmDialog
        objectName: "cleanupConfirmDialog"
        title: "确认永久删除"
        modal: true; anchors.centerIn: Overlay.overlay
        width: Math.min(page.width, 540); height: Math.min(page.height, 390)
        standardButtons: Dialog.Ok | Dialog.Cancel
        onOpened: standardButton(Dialog.Ok).text = "永久删除"
        contentItem: ScrollView {
            TextArea {
                text: cleanupModel.confirmationText; font.pixelSize: 14; readOnly: true
                wrapMode: Text.Wrap; color: page.ink; selectByMouse: true
                background: Rectangle { color: page.surface }
            }
        }
        background: Rectangle { color: page.surface; radius: 9; border.color: page.outline }
        onAccepted: cleanupModel.executeSelected()
    }
    Dialog {
        id: historyDialog
        title: "最近清理记录"
        modal: true; anchors.centerIn: Overlay.overlay
        width: Math.min(page.width, 640); height: Math.min(page.height, 380)
        standardButtons: Dialog.Close
        ScrollView { anchors.fill: parent; TextArea {
            text: cleanupModel.history.length ? cleanupModel.history.join("\n\n") : "暂无清理记录"
            readOnly: true; wrapMode: Text.Wrap; selectByMouse: true
        } }
    }
    Dialog {
        id: reportDialog
        title: "跳过项目（最多 32 条）"
        modal: true; anchors.centerIn: Overlay.overlay
        width: Math.min(page.width, 640); height: Math.min(page.height, 380)
        standardButtons: Dialog.Close
        ScrollView { anchors.fill: parent; TextArea {
            text: cleanupModel.reportNotes.join("\n\n"); readOnly: true; wrapMode: Text.Wrap; selectByMouse: true
        } }
    }
}
