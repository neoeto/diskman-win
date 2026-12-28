import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs

ColumnLayout {
    id: page
    objectName: "analysisPage"
    required property color surface
    required property color outline
    required property color ink
    required property color muted
    required property color accent
    required property bool dark
    property string initialPath: ""
    readonly property bool pendingPath: !scanModel.busy && pathInput.text.trim().length > 0 && pathInput.text.trim() !== scanModel.rootPath
    property string selectedFile: ""
    property int selectedRow: -1
    property int listHoverRow: -1
    property bool sunburstMode: false
    property bool categoryView: false
    property var selectionDetails: (selectedRow >= 0 && selectedFile.length && !scanModel.actionBusy) ? scanModel.entryDetails(selectedRow,selectedFile) : ({})
    property var operationDetails: ({})
    function chooseFolder(folderUrl) {
        const path = scanModel.localFolderPath(folderUrl)
        if (path.length) pathInput.text = path
    }
    function openEntryMenu() {
        if (page.selectionDetails.path && !scanModel.actionBusy) entryMenu.popup()
    }
    function showEntryProperties() {
        operationDetails = scanModel.entryDetails(selectedRow,selectedFile)
        if (operationDetails.path) propertiesDialog.open()
    }
    function requestRecycle() {
        operationDetails = scanModel.prepareEntryRecycle(selectedRow,selectedFile)
        recycleDialog.open()
    }
    function applyFilter() {
        if (scanModel.filterBusy || scanModel.actionBusy || (minimumSize.text.length && !minimumSize.acceptableInput)) return
        scanModel.applyFileFilter(searchField.text, searchScope.currentIndex === 1, categoryChoice.currentIndex - 1,
            minimumSize.text.length ? Number(minimumSize.text) : 0, ageChoice.days[ageChoice.currentIndex], sortChoice.currentIndex)
    }
    function resetFilter() {
        searchField.text = ""; searchScope.currentIndex = 0; categoryChoice.currentIndex = 0
        minimumSize.text = ""; ageChoice.currentIndex = 0; sortChoice.currentIndex = 0
        applyFilter()
    }
    function openFileAnalysis() { categoryView = true; resetFilter() }
    function selectEntry(index, path) {
        selectedRow = index
        selectedFile = path
    }
    Connections {
        target: scanModel
        function onModelReset() { page.selectedRow = -1; page.listHoverRow = -1; page.selectedFile = ""; if (recycleDialog.visible) recycleDialog.reject(); if (propertiesDialog.visible) propertiesDialog.close(); if (entryMenu.visible) entryMenu.close() }
    }
    spacing: scanModel.fileAnalysis ? 8 : 12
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
    component FilterCombo: ComboBox {
        id: combo
        implicitHeight: 32
        font.pixelSize: 12
        hoverEnabled: true
        palette.text: page.ink; palette.buttonText: page.ink; palette.base: page.surface; palette.button: page.surface
        palette.window: page.surface; palette.windowText: page.ink; palette.highlight: page.accent; palette.highlightedText: page.ink
        palette.dark: page.ink
        background: Rectangle { color: page.surface; border.color: combo.activeFocus || combo.popup.visible ? page.accent : page.outline; radius: 6 }
        contentItem: Text {
            text: combo.displayText; font: combo.font
            color: combo.enabled ? page.ink : page.muted
            leftPadding: 8; rightPadding: 2; verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight
        }
        delegate: ItemDelegate {
            id: option
            required property int index
            required property string modelData
            readonly property bool chosen: combo.currentIndex === index
            objectName: combo.objectName + "Option" + index
            text: modelData
            width: ListView.view ? ListView.view.width : combo.width
            implicitHeight: 34
            hoverEnabled: true
            highlighted: combo.highlightedIndex === index
            contentItem: Text {
                text: option.text; font.pixelSize: combo.font.pixelSize
                font.weight: option.chosen ? Font.DemiBold : Font.Normal
                color: page.ink; verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight
            }
            background: Rectangle {
                radius: 5
                color: option.chosen ? (page.dark ? "#293b58" : "#dce9ff")
                    : option.highlighted || option.hovered ? (page.dark ? "#343c49" : "#edf2fa") : page.surface
                Rectangle {
                    visible: option.chosen; width: 3; height: parent.height - 12
                    anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter
                    radius: 2; color: page.accent
                }
            }
        }
        popup: Popup {
            y: combo.height + 3; width: combo.width; padding: 4
            height: Math.min(contentItem.implicitHeight + topPadding + bottomPadding, combo.Window.height - 16)
            topMargin: 8; bottomMargin: 8
            contentItem: ListView {
                clip: true; implicitHeight: contentHeight
                model: combo.delegateModel; currentIndex: combo.highlightedIndex
                highlightMoveDuration: 0
                ScrollIndicator.vertical: ScrollIndicator { }
            }
            background: Rectangle { color: page.surface; border.color: page.outline; radius: 7 }
        }
    }
    component FilterField: TextField {
        implicitHeight: 32; font.pixelSize: 12
        color: page.ink; placeholderTextColor: page.muted; selectByMouse: true
        background: Rectangle { color: page.surface; border.color: parent.activeFocus ? page.accent : page.outline; radius: 6 }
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
            objectName: "analysisPathInput"
            Layout.fillWidth: true
            implicitHeight: 37
            text: page.initialPath
            placeholderText: "输入本地磁盘或目录路径"
            color: page.ink; placeholderTextColor: page.muted
            selectByMouse: true
            enabled: !scanModel.busy && !scanModel.filterBusy && !scanModel.actionBusy
            background: Rectangle { color: page.surface; radius: 6; border.color: pathInput.activeFocus ? page.accent : page.outline }
        }
        FilterCombo {
            id: engineChoice
            objectName: "scanEngineChoice"
            model: ["标准扫描", "MFT 辅助（实验）"]
            currentIndex: scanModel.mftMode ? 1 : 0
            enabled: !scanModel.busy && !scanModel.filterBusy && !scanModel.actionBusy
            Layout.preferredWidth: 170; implicitHeight: 37
            onActivated: scanModel.mftMode = currentIndex === 1
            ToolTip.visible: hovered && !popup.visible; ToolTip.delay: 500
            ToolTip.text: "MFT 辅助仅适用于本地固定 NTFS 整卷，权限不足或不支持时回退标准扫描。"
        }
        PrimaryButton { text: "选择目录"; secondary: true; enabled: !scanModel.busy && !scanModel.filterBusy && !scanModel.actionBusy; onClicked: folderDialog.open() }
        PrimaryButton {
            objectName: "startScanButton"
            text: scanModel.busy ? "取消扫描" : "开始扫描"
            enabled: !scanModel.filterBusy && !scanModel.actionBusy && (scanModel.busy || pathInput.text.trim().length > 0)
            onClicked: {
                page.selectedFile = ""
                if (scanModel.busy) scanModel.cancel()
                else {
                    scanModel.startScan(pathInput.text)
                    if (scanModel.busy) pathInput.text = scanModel.rootPath
                }
            }
        }
    }
    FolderDialog {
        id: folderDialog
        title: "选择需要分析的目录"
        onAccepted: page.chooseFolder(selectedFolder)
    }
    Menu {
        id: entryMenu
        objectName: "entryMenu"
        palette.window: page.surface; palette.windowText: page.ink; palette.text: page.ink; palette.base: page.surface
        MenuItem { text: "在资源管理器中定位"; onTriggered: scanModel.revealEntry(page.selectedRow,page.selectedFile) }
        MenuItem { text: "复制完整路径"; onTriggered: scanModel.copyEntryPath(page.selectedRow,page.selectedFile) }
        MenuItem { text: "查看属性"; onTriggered: page.showEntryProperties() }
        MenuSeparator {}
        MenuItem { text: "移入回收站…"; enabled: !!page.selectionDetails.canRecycle; onTriggered: page.requestRecycle() }
    }
    Dialog {
        id: propertiesDialog
        objectName: "entryPropertiesDialog"
        title: "项目属性 · 扫描快照"
        modal: true; anchors.centerIn: Overlay.overlay; width: Math.min(510,page.width)
        padding: 16
        background: Rectangle { radius: 10; color: page.surface; border.color: page.outline }
        palette.window: page.surface; palette.windowText: page.ink; palette.text: page.ink; palette.base: page.surface
        footer: Item {
            implicitHeight: 56
            RowLayout { anchors.fill: parent; anchors.margins: 12; Item { Layout.fillWidth: true } PrimaryButton { text: "关闭"; secondary: true; onClicked: propertiesDialog.close() } }
        }
        ColumnLayout {
            width: parent.width; spacing: 9
            Text { text: page.operationDetails.name || ""; color: page.ink; font.pixelSize: 16; font.weight: Font.DemiBold; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; textFormat: Text.PlainText }
            ScrollView {
                Layout.fillWidth: true; Layout.preferredHeight: Math.min(85,pathDisplay.implicitHeight+4); clip: true
                contentWidth: availableWidth
                TextArea { id: pathDisplay; text: page.operationDetails.path || ""; readOnly: true; selectByMouse: true; wrapMode: TextEdit.WrapAnywhere; textFormat: TextEdit.PlainText; color: page.muted; font.pixelSize: 12; padding: 0; background: null }
            }
            Rectangle { height: 1; Layout.fillWidth: true; color: page.outline }
            Text { text: "类型：" + (page.operationDetails.category || ""); color: page.ink }
            Text { text: "逻辑大小：" + (page.operationDetails.logicalSize || ""); color: page.ink }
            Text { text: "已知占用：" + (page.operationDetails.allocatedSize || ""); color: page.ink }
            Text { text: "最后修改：" + (page.operationDetails.modified || ""); color: page.ink }
            Text { text: "数据来自最近一次扫描，实际文件可能已发生变化。"; color: page.muted; font.pixelSize: 11; Layout.fillWidth: true; wrapMode: Text.WordWrap }
        }
    }
    Dialog {
        id: recycleDialog
        objectName: "entryRecycleDialog"
        title: page.operationDetails.ready ? "确认移入回收站" : "暂不支持此操作"
        modal: true; anchors.centerIn: Overlay.overlay; width: Math.min(540,page.width)
        padding: 16
        background: Rectangle { radius: 10; color: page.surface; border.color: page.outline }
        closePolicy: Popup.CloseOnEscape
        palette.window: page.surface; palette.windowText: page.ink; palette.text: page.ink; palette.base: page.surface
        onOpened: cancelRecycleButton.forceActiveFocus()
        footer: Item {
            implicitHeight: 58
            RowLayout {
                anchors.fill: parent; anchors.margins: 12; spacing: 8
                Item { Layout.fillWidth: true }
                PrimaryButton { id: cancelRecycleButton; text: "取消"; secondary: true; onClicked: recycleDialog.reject() }
                PrimaryButton {
                    text: "移入回收站"; enabled: !!page.operationDetails.ready
                    background: Rectangle { radius: 6; color: !parent.enabled ? page.outline : parent.down ? "#942528" : parent.hovered ? "#c83b3d" : "#b52f32" }
                    onClicked: recycleDialog.accept()
                }
            }
        }
        onAccepted: if (page.operationDetails.ready) scanModel.confirmEntryRecycle()
        onRejected: scanModel.cancelEntryRecycle()
        onClosed: scanModel.cancelEntryRecycle()
        ColumnLayout {
            width: parent.width; spacing: 10
            Text { text: page.operationDetails.ready ? "将下列单个文件移入 Windows 回收站？" : (page.operationDetails.message || "文件无法安全回收"); color: page.ink; font.pixelSize: 14; Layout.fillWidth: true; wrapMode: Text.WordWrap; textFormat: Text.PlainText }
            Rectangle {
                visible: !!page.operationDetails.ready; Layout.fillWidth: true; implicitHeight: review.implicitHeight + 20; radius: 7; color: page.dark ? "#303746" : "#eaf1fc"
                ColumnLayout {
                    id: review; anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 10; spacing: 5
                    Text { text: page.operationDetails.name || ""; color: page.ink; font.pixelSize: 15; font.weight: Font.DemiBold; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; textFormat: Text.PlainText }
                    ScrollView {
                        Layout.fillWidth: true; Layout.preferredHeight: Math.min(90,reviewPath.implicitHeight+4); clip: true
                        contentWidth: availableWidth
                        TextArea { id: reviewPath; text: page.operationDetails.path || ""; readOnly: true; selectByMouse: true; wrapMode: TextEdit.WrapAnywhere; textFormat: TextEdit.PlainText; color: page.muted; font.pixelSize: 12; padding: 0; background: null }
                    }
                    Text { text: "逻辑大小：" + (page.operationDetails.logicalSize || ""); color: page.ink }
                    Text { text: "已知占用：" + (page.operationDetails.allocatedSize || ""); color: page.ink }
                    Text { text: "最后修改：" + (page.operationDetails.modified || ""); color: page.ink }
                }
            }
            Text { visible: !!page.operationDetails.ready; text: "回收站仍占用磁盘空间。操作前将再次核对文件，拒绝无法安全回收的情况。确认后将重新扫描。若 Windows 提示永久删除，请取消。"; color: page.muted; font.pixelSize: 12; Layout.fillWidth: true; wrapMode: Text.WordWrap }
        }
    }
    Rectangle {
        Layout.fillWidth: true; implicitHeight: scanModel.fileAnalysis ? 62 : 78; radius: 9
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
        BusyIndicator { running: scanModel.busy || scanModel.filterBusy || scanModel.actionBusy; visible: running; implicitWidth: 22; implicitHeight: 22 }
        Text {
            text: page.pendingPath && !scanModel.filterBusy && !scanModel.actionBusy
                ? (scanModel.hasResults ? "目录已更改，点击开始扫描 · 当前展示上次扫描结果" : "已选择目录，请点击开始扫描")
                : scanModel.filterStatus.length ? scanModel.filterStatus : scanModel.status
            color: page.pendingPath ? page.accent : page.ink; font.pixelSize: 12; Layout.fillWidth: true; elide: Text.ElideRight
        }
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
        PrimaryButton { text: "↑ 上一级"; secondary: true; enabled: scanModel.canUp && !scanModel.actionBusy; onClicked: { page.selectedFile = ""; scanModel.up() } }
        Text {
            text: scanModel.fileAnalysis ? "全扫描范围 · 文件分析" : scanModel.largest ? "全局最大的 100 个文件" : (scanModel.currentPath || "尚未扫描")
            color: page.ink; font.pixelSize: 13; font.weight: Font.DemiBold
            elide: Text.ElideMiddle; Layout.fillWidth: true
        }
        PrimaryButton {
            text: scanModel.allocatedMode ? "按逻辑大小" : "按分配空间"
            secondary: true; enabled: scanModel.hasResults && scanModel.canAllocated && !scanModel.busy && !scanModel.filterBusy && !scanModel.actionBusy
            onClicked: { page.selectedFile = ""; scanModel.setAllocatedMode(!scanModel.allocatedMode) }
        }
        PrimaryButton {
            text: scanModel.largest ? "返回目录" : "大文件"
            secondary: true; enabled: scanModel.hasResults && !scanModel.busy && !scanModel.actionBusy
            visible: !scanModel.fileAnalysis
            onClicked: { page.selectedFile = ""; scanModel.showLargest(!scanModel.largest) }
        }
        PrimaryButton {
            text: scanModel.fileAnalysis ? "返回目录" : "分类筛选"
            objectName: "fileAnalysisButton"
            secondary: !scanModel.fileAnalysis; enabled: scanModel.hasResults && !scanModel.busy && !scanModel.filterBusy && !scanModel.actionBusy
            onClicked: scanModel.fileAnalysis ? scanModel.leaveFileAnalysis() : page.openFileAnalysis()
        }
    }
    Rectangle {
        Layout.fillWidth: true; visible: scanModel.fileAnalysis
        implicitHeight: filterLayout.implicitHeight + 16
        radius: 9; color: page.surface; border.color: page.outline
        ColumnLayout {
            id: filterLayout
            anchors.fill: parent; anchors.margins: 8; spacing: 6
            RowLayout {
                Layout.fillWidth: true; enabled: !scanModel.filterBusy && !scanModel.actionBusy
                FilterField { id: searchField; objectName: "fileSearch"; Layout.fillWidth: true; Layout.minimumWidth: 90; placeholderText: searchScope.currentIndex === 1 ? "搜索完整路径" : "搜索名称 / 扩展名"; onAccepted: page.applyFilter() }
                FilterCombo { id: searchScope; model: ["文件名", "完整路径"]; Layout.preferredWidth: 98 }
                FilterCombo { id: categoryChoice; objectName: "fileCategory"; model: ["全部类型", "视频", "图片", "音频", "文档", "压缩包", "程序", "磁盘映像", "代码与配置", "其他"]; Layout.preferredWidth: 126 }
            }
            RowLayout {
                Layout.fillWidth: true; spacing: 5
                Text { text: "最小 MiB"; color: page.muted; font.pixelSize: 11 }
                FilterField { id: minimumSize; Layout.preferredWidth: 85; Layout.minimumWidth: 65; placeholderText: "不限"; enabled: !scanModel.filterBusy && !scanModel.actionBusy; validator: DoubleValidator { bottom: 0; top: 1099511627775; decimals: 2; notation: DoubleValidator.StandardNotation; locale: "C" } onAccepted: page.applyFilter() }
                FilterCombo { id: ageChoice; property var days: [0,30,90,180,365]; model: ["修改时间不限", "30 天未修改", "90 天未修改", "180 天未修改", "365 天未修改"]; Layout.fillWidth: true; Layout.minimumWidth: 115; enabled: !scanModel.filterBusy && !scanModel.actionBusy }
                FilterCombo { id: sortChoice; model: ["大小降序", "大小升序", "名称升序", "最新修改", "最早修改"]; Layout.preferredWidth: 108; enabled: !scanModel.filterBusy && !scanModel.actionBusy }
                PrimaryButton { text: "重置"; secondary: true; implicitHeight: 32; leftPadding: 8; rightPadding: 8; enabled: !scanModel.filterBusy && !scanModel.actionBusy; onClicked: page.resetFilter() }
                PrimaryButton { text: scanModel.filterBusy ? "取消筛选" : "应用筛选"; implicitHeight: 32; leftPadding: 8; rightPadding: 8; enabled: !scanModel.actionBusy && (scanModel.filterBusy || !minimumSize.text.length || minimumSize.acceptableInput); onClicked: scanModel.filterBusy ? scanModel.cancelFileFilter() : page.applyFilter() }
            }
        }
    }
    SplitView {
        id: workspace
        Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: 120
        orientation: Qt.Horizontal
        handle: Rectangle {
            implicitWidth: 7; implicitHeight: 7; color: SplitHandle.hovered || SplitHandle.pressed ? page.accent : "transparent"
            radius: 3
        }
        Rectangle {
            visible: !scanModel.largest
            SplitView.minimumWidth: 220
            SplitView.preferredWidth: workspace.width * 0.57
            radius: 9; color: page.surface; border.color: page.outline; clip: true
            ColumnLayout {
                anchors.fill: parent; anchors.margins: 10; spacing: 7
                RowLayout {
                    Layout.fillWidth: true; spacing: 4
                    Text { text: scanModel.fileAnalysis ? scanModel.filteredSize : "空间分布"; color: page.ink; font.pixelSize: 14; font.weight: Font.DemiBold; Layout.fillWidth: true; elide: Text.ElideRight }
                    PrimaryButton { text: "分类"; visible: scanModel.fileAnalysis; secondary: !page.categoryView; implicitHeight: 30; leftPadding: 8; rightPadding: 8; onClicked: page.categoryView = true }
                    PrimaryButton { text: "矩形树图"; secondary: page.sunburstMode || (scanModel.fileAnalysis && page.categoryView); implicitHeight: 30; leftPadding: 8; rightPadding: 8; onClicked: { page.categoryView = false; page.sunburstMode = false } }
                    PrimaryButton { text: "旭日图"; secondary: !page.sunburstMode || (scanModel.fileAnalysis && page.categoryView); implicitHeight: 30; leftPadding: 8; rightPadding: 8; onClicked: { page.categoryView = false; page.sunburstMode = true } }
                }
                Item {
                    Layout.fillWidth: true; Layout.fillHeight: true
                    AnalysisChart {
                        id: chartView
                        anchors.fill: parent
                        visible: !(scanModel.fileAnalysis && page.categoryView)
                        fileAnalysis: scanModel.fileAnalysis
                        surface: page.surface; outline: page.outline; ink: page.ink; muted: page.muted; accent: page.accent; dark: page.dark
                        chartData: scanModel.treemap; sunburst: page.sunburstMode; allocated: scanModel.allocatedMode
                        selectedRow: page.selectedRow; listHoverRow: page.listHoverRow
                        onSelected: (row, nodeId, path) => { page.selectEntry(row,path); entries.positionViewAtIndex(row,ListView.Contain) }
                        onOpened: nodeId => scanModel.openNode(nodeId)
                    }
                    ListView {
                        id: categoryList
                        objectName: "categoryList"
                        anchors.fill: parent; visible: scanModel.fileAnalysis && page.categoryView
                        model: scanModel.categories; clip: true; spacing: 3
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                        header: Item {
                            width: categoryList.width; height: 30
                            Text { anchors.fill: parent; text: "按当前条件统计 · 点击类型筛选（再次点击取消）"; color: page.muted; font.pixelSize: 11; wrapMode: Text.WordWrap }
                        }
                        delegate: Button {
                            id: categoryRow
                            required property var modelData
                            width: Math.max(0, categoryList.width - 8); height: 48
                            enabled: !scanModel.filterBusy && !scanModel.actionBusy
                            onClicked: { categoryChoice.currentIndex = scanModel.activeCategory === modelData.categoryId ? 0 : modelData.categoryId + 1; page.applyFilter() }
                            background: Rectangle { radius: 5; color: categoryRow.hovered || scanModel.activeCategory === categoryRow.modelData.categoryId ? (page.dark ? "#303746" : "#eaf1fc") : "transparent"; border.color: scanModel.activeCategory === categoryRow.modelData.categoryId ? page.accent : "transparent" }
                            contentItem: ColumnLayout {
                                spacing: 3
                                RowLayout {
                                    Layout.fillWidth: true; spacing: 5
                                    Rectangle { width: 8; height: 8; radius: 2; color: ["#397bc2","#25857d","#7867b0","#ad7038","#587992","#a45b7c","#6778cb","#439ca0","#8391a4"][categoryRow.modelData.categoryId] }
                                    Text { text: categoryRow.modelData.name; color: page.ink; font.pixelSize: 12; Layout.fillWidth: true; elide: Text.ElideRight }
                                    Text { text: categoryRow.modelData.count + " 个"; color: page.muted; font.pixelSize: 11 }
                                    Text { text: categoryRow.modelData.size; color: page.ink; font.pixelSize: 12; horizontalAlignment: Text.AlignRight; Layout.preferredWidth: 76 }
                                    Text { text: (categoryRow.modelData.ratio*100).toFixed(1)+"%"; color: page.muted; font.pixelSize: 11; horizontalAlignment: Text.AlignRight; Layout.preferredWidth: 45 }
                                }
                                Rectangle { Layout.fillWidth: true; height: 4; radius: 2; color: page.outline; Rectangle { height: parent.height; width: parent.width * Math.min(1,categoryRow.modelData.ratio); radius: 2; color: page.accent } }
                            }
                            ToolTip.visible: hovered; ToolTip.delay: 450
                            ToolTip.text: modelData.name + " · " + modelData.count + " 个文件\n逻辑大小：" + modelData.logicalSize + "\n已知占用：" + modelData.allocatedSize + "\n分配未知：" + modelData.unknown + " 个"
                        }
                    }
                    Text {
                        anchors.centerIn: parent; width: Math.max(0,parent.width-12); horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap
                        visible: scanModel.fileAnalysis && page.categoryView ? scanModel.categories.length === 0 : scanModel.treemap.length === 0
                        text: scanModel.filterBusy ? "正在筛选…" : scanModel.fileAnalysis ? "没有可绘制的匹配数据" : scanModel.busy ? "正在扫描…" : scanModel.hasResults ? "当前目录没有可视化的非零大小项目" : "选择目录后点击开始扫描"
                        color: page.muted; font.pixelSize: 13
                    }
                }
                Text { text: scanModel.fileAnalysis && page.categoryView ? "分类统计不包含分类筛选本身，方便比较其他类型" : scanModel.fileAnalysis ? "匹配文件占比 · 单击定位列表 · 悬停查看详情" : "单击定位列表 · 双击进入目录 · 悬停查看详情"; color: page.muted; font.pixelSize: 11; Layout.fillWidth: true; elide: Text.ElideRight }
            }
        }
    Rectangle {
        SplitView.fillWidth: true; SplitView.minimumWidth: 260; SplitView.preferredWidth: Math.max(290, workspace.width * 0.43)
        radius: 9; color: page.surface; border.color: page.outline; clip: true
        ColumnLayout {
            anchors.fill: parent; anchors.margins: 7; spacing: 2
            RowLayout {
                Layout.fillWidth: true; Layout.leftMargin: 9; Layout.rightMargin: 9
                Text { text: scanModel.fileAnalysis ? "匹配文件" : scanModel.largest ? "大文件列表" : "文件夹与文件"; color: page.ink; font.pixelSize: 14; font.weight: Font.DemiBold; Layout.fillWidth: true; elide: Text.ElideRight }
                Text { text: scanModel.count + " 项"; color: page.muted; font.pixelSize: 11 }
                PrimaryButton { text: "操作 ▾"; objectName: "entryActionsButton"; secondary: true; implicitHeight: 28; leftPadding: 7; rightPadding: 7; enabled: !!page.selectionDetails.path && !scanModel.actionBusy; onClicked: page.openEntryMenu() }
            }
            RowLayout {
                Layout.fillWidth: true; Layout.leftMargin: 9; Layout.rightMargin: 13
                Text { text: "名称"; color: page.muted; font.pixelSize: 12; Layout.fillWidth: true }
                Text { text: "占比"; color: page.muted; font.pixelSize: 12; Layout.preferredWidth: 46; horizontalAlignment: Text.AlignRight }
                Text { text: scanModel.allocatedMode ? (scanModel.fileAnalysis ? "已知分配" : "已知分配 ↓") : (scanModel.fileAnalysis ? "逻辑大小" : "逻辑大小 ↓"); color: page.muted; font.pixelSize: 12; Layout.preferredWidth: 85; horizontalAlignment: Text.AlignRight }
            }
            Rectangle { height: 1; color: page.outline; Layout.fillWidth: true }
            ListView {
                id: entries
                enabled: !scanModel.actionBusy
                model: scanModel
                Layout.fillWidth: true; Layout.fillHeight: true
                clip: true; reuseItems: true
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                delegate: Rectangle {
                    id: row
                    required property int index
                    required property var nodeId
                    required property string entryName
                    required property bool isDirectory
                    required property string entrySize
                    required property real entryRatio
                    required property string entryPath
                    required property string entryNote
                    required property string entryModified
                    required property string entryCategory
                    width: Math.max(0, entries.width - 9)
                    height: scanModel.fileAnalysis ? 65 : scanModel.largest ? 51 : 36; radius: 5
                    color: page.selectedRow === index || chartView.hoveredRow === index || hover.hovered ? (page.dark ? "#303746" : "#eaf1fc") : "transparent"
                    Rectangle { width: 3; height: parent.height - 8; anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter; radius: 2; color: page.accent; visible: page.selectedRow === row.index }
                    activeFocusOnTab: true
                    HoverHandler { id: hover; onHoveredChanged: {
                        if (hovered) page.listHoverRow = row.index
                        else if (page.listHoverRow === row.index) page.listHoverRow = -1
                    } }
                    RowLayout {
                        anchors.fill: parent; anchors.leftMargin: 9; anchors.rightMargin: 9; spacing: 8
                        Rectangle {
                            width: 23; height: 20; radius: 4
                            color: row.isDirectory ? "#f2c66c" : (page.dark ? "#475569" : "#dce5f3")
                            Text { anchors.centerIn: parent; text: row.isDirectory ? "▸" : "–"; color: row.isDirectory ? "#80560e" : page.muted; font.pixelSize: 13 }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true; spacing: 2
                            Text { text: row.entryName; textFormat: Text.PlainText; color: page.ink; font.pixelSize: 13; elide: Text.ElideRight; Layout.fillWidth: true }
                            Text { visible: scanModel.largest || scanModel.fileAnalysis; text: row.entryPath; textFormat: Text.PlainText; color: page.muted; font.pixelSize: 10; elide: Text.ElideMiddle; Layout.fillWidth: true }
                            Text { visible: scanModel.fileAnalysis; text: row.entryCategory + " · " + row.entryModified; color: page.muted; font.pixelSize: 10; elide: Text.ElideRight; Layout.fillWidth: true }
                        }
                        Rectangle {
                            visible: entries.width >= 400; width: 40; height: 5; radius: 2; color: page.outline
                            Rectangle { height: parent.height; radius: 2; width: parent.width * Math.min(1, row.entryRatio); color: page.accent }
                        }
                        Text { text: (row.entryRatio * 100).toFixed(1) + "%"; color: page.muted; font.pixelSize: 11; Layout.preferredWidth: 45; horizontalAlignment: Text.AlignRight }
                        Text { text: row.entrySize; color: page.ink; font.pixelSize: 13; Layout.preferredWidth: 85; horizontalAlignment: Text.AlignRight }
                    }
                    TapHandler {
                        onTapped: { row.forceActiveFocus(); page.selectEntry(row.index, row.entryPath) }
                        onDoubleTapped: if (row.isDirectory) scanModel.openNode(row.nodeId)
                    }
                    TapHandler {
                        acceptedButtons: Qt.RightButton
                        onTapped: { row.forceActiveFocus(); page.selectEntry(row.index,row.entryPath); page.openEntryMenu() }
                    }
                    Keys.onPressed: event => {
                        if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier))) {
                            page.selectEntry(row.index,row.entryPath); page.openEntryMenu(); event.accepted = true
                        }
                    }
                    Keys.onReturnPressed: if (row.isDirectory) scanModel.openNode(row.nodeId); else page.selectEntry(row.index, row.entryPath)
                    ToolTip.visible: hover.hovered && page.listHoverRow === row.index
                    ToolTip.delay: 800
                    ToolTip.text: entryPath + "\n" + entryNote + "\n修改时间：" + entryModified
                }
                Text {
                    anchors.centerIn: parent
                    visible: entries.count === 0
                    text: scanModel.filterBusy ? "正在筛选…" : scanModel.fileAnalysis ? "没有匹配文件" : scanModel.busy ? "扫描进行中…" : scanModel.hasResults ? "该目录没有可显示的项目" : "选择目录后点击开始扫描"
                    color: page.muted; font.pixelSize: 14
                }
            }
        }
    }
    }
    Text {
        visible: page.selectedFile.length > 0
        text: page.selectedFile; color: page.muted; font.pixelSize: 11
        Layout.fillWidth: true; elide: Text.ElideMiddle
    }
    Text {
        visible: scanModel.actionStatus.length > 0
        text: scanModel.actionStatus; color: page.ink; font.pixelSize: 12; Layout.fillWidth: true; elide: Text.ElideRight
    }
    Text {
        visible: scanModel.engineSummary.length > 0
        text: scanModel.engineSummary; color: page.ink; font.pixelSize: 11; Layout.fillWidth: true; elide: Text.ElideRight
        ToolTip.visible: engineSummaryHover.hovered; ToolTip.text: text; ToolTip.delay: 500
        HoverHandler { id: engineSummaryHover }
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
