import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: chart
    objectName: "analysisChart"
    required property color surface
    required property color ink
    required property color muted
    required property color outline
    required property color accent
    required property bool dark
    property var chartData: []
    property bool sunburst: false
    property bool fileAnalysis: false
    property bool allocated: false
    property int selectedRow: -1
    property int listHoverRow: -1
    readonly property int hoveredRow: hoverMark ? hoverMark.row : -1
    property var marks: []
    property var hoverMark: null
    property bool tooltipReady: false
    property real pointerX: 0
    property real pointerY: 0
    property var chartColors: ["#397bc2", "#25857d", "#7867b0", "#ad7038", "#587992", "#a45b7c"]
    signal selected(int row, var nodeId, string path)
    signal opened(var nodeId)

    function partition(nodes, x, y, w, h) {
        if (nodes.length === 0) return []
        if (nodes.length === 1) return [{data:nodes[0], x:x, y:y, w:w, h:h}]
        let total = 0
        for (let n of nodes) total += n.bytes
        let k = 1, first = nodes[0].bytes
        while (k < nodes.length - 1 && Math.abs(first + nodes[k].bytes - total/2) < Math.abs(first - total/2))
            first += nodes[k++].bytes
        let f = first/total
        if (w >= h) return partition(nodes.slice(0,k),x,y,w*f,h).concat(partition(nodes.slice(k),x+w*f,y,w*(1-f),h))
        return partition(nodes.slice(0,k),x,y,w,h*f).concat(partition(nodes.slice(k),x,y+h*f,w,h*(1-f)))
    }
    function rebuild() {
        let next = [], w = plot.width, h = plot.height
        if (w <= 0 || h <= 0 || chartData.length === 0) { marks = []; clearHover(); plot.requestPaint(); return }
        if (!sunburst) {
            // Use actual viewport dimensions rather than a fixed nominal aspect ratio.
            for (let box of partition(chartData, 0, 0, w, h)) {
                let n = box.data
                let p = {data:n, top:n, row:n.row, level:0, x:box.x+1, y:box.y+1, w:Math.max(0,box.w-2), h:Math.max(0,box.h-2), color:chartColors[n.colorIndex]}
                next.push(p)
                if (p.w >= 70 && p.h >= 66 && n.children && n.children.length) {
                    for (let child of partition(n.children,p.x+3,p.y+36,p.w-6,p.h-39)) {
                        next.push({data:child.data,top:n,row:n.row,level:1,x:child.x+1,y:child.y+1,w:Math.max(0,child.w-2),h:Math.max(0,child.h-2),color:p.color})
                    }
                }
            }
        } else {
            let r = Math.max(0,Math.min(w,h)/2-5), cx=w/2, cy=h/2, start=-Math.PI/2
            let total=0
            for(let n of chartData) total+=n.bytes
            for(let n of chartData) {
                let end=start+2*Math.PI*n.bytes/total, hasChildren=n.children && n.children.length>0
                let p={data:n,top:n,row:n.row,level:0,cx:cx,cy:cy,r0:r*.29,r1:hasChildren?r*.63:r,a:start,b:end,color:chartColors[n.colorIndex]}
                next.push(p)
                if(hasChildren) {
                    let subtotal=0
                    for(let c of n.children) subtotal+=c.bytes
                    let a=start
                    for(let c of n.children) {
                        let b=a+(end-start)*c.bytes/subtotal
                        next.push({data:c,top:n,row:n.row,level:1,cx:cx,cy:cy,r0:r*.63,r1:r,a:a,b:b,color:p.color})
                        a=b
                    }
                }
                start=end
            }
        }
        marks=next; clearHover(); plot.requestPaint()
    }
    function clearHover() { hoverDelay.stop(); tooltipReady=false; hoverMark=null; plot.requestPaint() }
    function hit(x,y) {
        for(let i=marks.length-1;i>=0;--i) {
            let m=marks[i]
            if(!sunburst) {
                if(x>=m.x && x<m.x+m.w && y>=m.y && y<m.y+m.h) return m
            } else {
                let dx=x-m.cx,dy=y-m.cy,rad=Math.sqrt(dx*dx+dy*dy),a=Math.atan2(dy,dx)
                if(a < -Math.PI/2) a+=2*Math.PI
                if(rad>=m.r0 && rad<=m.r1 && a>=m.a && a<m.b) return m
            }
        }
        return null
    }
    function move(x,y) {
        pointerX=x; pointerY=y
        let m=hit(x,y)
        if(m !== hoverMark) {
            const wasVisible=tooltipReady
            hoverDelay.stop(); hoverMark=m; tooltipReady=!!m && wasVisible
            if(m && !tooltipReady) hoverDelay.start()
            plot.requestPaint()
        }
    }
    function fitText(ctx,text,width) {
        if(width<12) return ""
        if(ctx.measureText(text).width<=width) return text
        while(text.length>1 && ctx.measureText(text+"…").width>width) text=text.slice(0,-1)
        return text+"…"
    }
    onChartDataChanged: rebuild()
    onSunburstChanged: rebuild()
    onSelectedRowChanged: plot.requestPaint()
    onListHoverRowChanged: plot.requestPaint()
    onDarkChanged: plot.requestPaint()
    onVisibleChanged: if(!visible) clearHover()
    Timer { id: hoverDelay; interval: 320; repeat: false; onTriggered: chart.tooltipReady=!!chart.hoverMark }

    Canvas {
        id: plot
        anchors.fill: parent
        onWidthChanged: chart.rebuild()
        onHeightChanged: chart.rebuild()
        onPaint: {
            let ctx=getContext("2d"); ctx.reset(); ctx.clearRect(0,0,width,height)
            if(!chart.marks.length) return
            for(let m of chart.marks) {
                if(!chart.sunburst && (m.w<=0 || m.h<=0)) continue
                let active=m.row>=0 && (m.row===chart.selectedRow || m.row===chart.listHoverRow || m.row===chart.hoveredRow)
                let pointed=chart.hoverMark===m
                ctx.beginPath()
                if(chart.sunburst) {
                    if(m.r1<=m.r0 || m.b<=m.a) continue
                    let pad=Math.min(.012,(m.b-m.a)*.15), a=m.a+pad,b=m.b-pad
                    ctx.arc(m.cx,m.cy,m.r1,a,b,false);ctx.arc(m.cx,m.cy,m.r0,b,a,true);ctx.closePath()
                } else ctx.rect(m.x,m.y,m.w,m.h)
                ctx.fillStyle=m.color;ctx.fill()
                if(m.level===1 || pointed) { ctx.fillStyle=pointed?"rgba(255,255,255,0.26)":"rgba(255,255,255,0.16)";ctx.fill() }
                ctx.lineWidth=pointed?2.5:active?1.5:1
                ctx.strokeStyle=pointed||active?"#ffffff":chart.surface;ctx.stroke()
                ctx.fillStyle="#ffffff"; ctx.textAlign="left"; ctx.textBaseline="middle"
                if(!chart.sunburst) {
                    if(m.w>34 && m.h>18) {
                        ctx.font=m.level===0?"bold 12px sans-serif":"11px sans-serif"
                        ctx.fillText(chart.fitText(ctx,m.data.name,m.w-10),m.x+5,m.y+10)
                        if(m.level===0 && m.w>55 && m.h>32) {ctx.font="11px sans-serif";ctx.fillText(chart.fitText(ctx,m.data.size,m.w-10),m.x+5,m.y+25)}
                    }
                } else {
                    let r=(m.r0+m.r1)/2,a=(m.a+m.b)/2, space=Math.min((m.b-m.a)*r-10,(m.r1-m.r0)*1.35)
                    if(space>35 && m.level===0) {
                        ctx.font="11px sans-serif";ctx.textAlign="center"
                        ctx.fillText(chart.fitText(ctx,m.data.name,space),m.cx+Math.cos(a)*r,m.cy+Math.sin(a)*r)
                    }
                }
            }
            if(chart.sunburst) {
                ctx.fillStyle=chart.ink;ctx.font="bold 12px sans-serif";ctx.textAlign="center";ctx.textBaseline="middle"
                ctx.fillText(chart.fileAnalysis ? "匹配文件" : "当前目录",width/2,height/2-5)
                ctx.fillStyle=chart.muted;ctx.font="10px sans-serif"
                ctx.fillText(chart.allocated?"已知占用":"逻辑大小",width/2,height/2+12)
            }
        }
    }
    MouseArea {
        anchors.fill: plot
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton
        cursorShape: chart.hoverMark && !chart.hoverMark.data.aggregate ? Qt.PointingHandCursor : Qt.ArrowCursor
        onPositionChanged: mouse => chart.move(mouse.x,mouse.y)
        onEntered: chart.move(mouseX,mouseY)
        onExited: chart.clearHover()
        onClicked: mouse => {
            let m=chart.hit(mouse.x,mouse.y)
            if(m && m.row>=0) chart.selected(m.row,m.top.nodeId,m.top.path||"")
        }
        onDoubleClicked: mouse => {
            let m=chart.hit(mouse.x,mouse.y)
            if(m && !m.top.aggregate && m.top.directory) {chart.clearHover();chart.opened(m.top.nodeId)}
        }
    }
    // One non-interactive, bounded tooltip shared by both charts. It follows the
    // cursor, flips at edges, and never steals pointer events from the chart.
    Rectangle {
        id: hint
        z: 4
        parent: Overlay.overlay || chart
        visible: chart.visible && chart.tooltipReady && chart.hoverMark !== null
        property point cursorPoint: chart.mapToItem(parent, chart.pointerX, chart.pointerY)
        width: Math.min(300,Math.max(0,chart.width-8))
        height: hintContent.implicitHeight+20
        x: Math.max(4,Math.min(parent.width-width-4,cursorPoint.x+14+width<=parent.width?cursorPoint.x+14:cursorPoint.x-width-12))
        y: Math.max(4,Math.min(parent.height-height-4,cursorPoint.y+17+height<=parent.height?cursorPoint.y+17:cursorPoint.y-height-12))
        radius: 9; color: chart.surface; border.color: chart.outline
        ColumnLayout {
            id: hintContent
            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 10
            spacing: 5
            RowLayout {
                Layout.fillWidth: true
                Rectangle { width: 9; height: 9; radius: 2; color: chart.hoverMark ? chart.hoverMark.color : chart.accent }
                Text { text: chart.hoverMark ? chart.hoverMark.data.name : ""; color: chart.ink; font.pixelSize: 14; font.weight: Font.DemiBold; Layout.fillWidth: true; elide: Text.ElideRight; textFormat: Text.PlainText }
            }
            Text { Layout.fillWidth: true; visible: text.length>0; text: chart.hoverMark ? (chart.hoverMark.data.path || "") : ""; textFormat: Text.PlainText; font.pixelSize: 11; color: chart.muted; wrapMode: Text.WrapAnywhere; maximumLineCount: 2; elide: Text.ElideMiddle }
            Rectangle { Layout.fillWidth: true; height: 1; color: chart.outline }
            Text { Layout.fillWidth: true; color: chart.ink; font.pixelSize: 12; text: chart.hoverMark ? (chart.hoverMark.data.aggregate ? "汇总大小："+chart.hoverMark.data.size : "逻辑大小："+chart.hoverMark.data.logicalSize) : "" }
            Text { Layout.fillWidth: true; visible: !!chart.hoverMark && !chart.hoverMark.data.aggregate; color: chart.ink; font.pixelSize: 12; text: chart.hoverMark && !chart.hoverMark.data.aggregate ? "已知占用："+chart.hoverMark.data.allocatedSize : "" }
            RowLayout {
                Layout.fillWidth: true
                Text { color: chart.muted; font.pixelSize: 11; text: chart.fileAnalysis ? "匹配文件占比" : "当前目录占比"; Layout.fillWidth: true }
                Text { color: chart.ink; font.pixelSize: 12; font.weight: Font.DemiBold; text: chart.hoverMark ? (chart.hoverMark.data.ratio*100).toFixed(2)+"%" : "" }
            }
            Rectangle { Layout.fillWidth: true; height: 4; radius: 2; color: chart.outline; Rectangle { width: parent.width*(chart.hoverMark?Math.min(1,chart.hoverMark.data.ratio):0); height: parent.height; radius: 2; color: chart.hoverMark?chart.hoverMark.color:chart.accent } }
            Text { Layout.fillWidth: true; color: chart.muted; font.pixelSize: 10; wrapMode: Text.WordWrap; text: chart.hoverMark ? (chart.hoverMark.data.aggregate ? "多个较小项目的汇总，请在列表中查看。" : chart.hoverMark.top.directory ? "单击定位列表 · 双击进入所属文件夹" : "单击定位文件") : "" }
        }
    }
}
