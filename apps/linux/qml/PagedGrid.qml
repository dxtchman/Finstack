import QtQuick
import QtQuick.Controls

// A grid over a long list from the core (a library, the albums, the songs), loaded a page at a time as it comes into
// view: the letter scrubber can jump into the middle of thousands without paging through what's before. Columns
// follow the width: a wider window gets more of them.
GridView {
    id: grid
    property string method: ""
    property var params: ({})
    property int pageSize: 100
    property int total: -1
    property var pages: ({})
    property var asked: ({})
    property int version: 0
    property int generation: 0
    property string error: ""
    property bool loading: false
    property real minCell: 150
    property real gapX: 12
    property real gapY: 16
    property real pad: 16
    property real padRight: 34
    property real textRoom: 44
    property real aspect: 1
    readonly property int columns: Math.max(1, Math.floor((width - pad - padRight + gapX) / (minCell + gapX)))
    readonly property real artW: Math.floor((width - pad - padRight - (columns - 1) * gapX) / columns)
    cellWidth: artW + gapX
    cellHeight: Math.round(artW * aspect + textRoom + gapY)
    leftMargin: pad
    rightMargin: Math.max(0, width - pad - columns * cellWidth)
    bottomMargin: win.bottomRoom
    model: Math.max(0, total)
    clip: true
    cacheBuffer: cellHeight   // a row ahead: the pictures in view are asked for first
    boundsBehavior: Flickable.StopAtBounds
    maximumFlickVelocity: 5000
    property bool scrubbed: false      // the letter scrubber is down the right instead of a scroll bar
    ScrollBar.vertical: GlassScrollBar { visible: !grid.scrubbed }
    property real lastY: 0
    onContentYChanged: { win.scrolledBy(contentY - lastY, contentY - originY); lastY = contentY }

    function reset() {
        generation++
        pages = ({})
        asked = ({})
        total = -1
        error = ""
        loading = false
        version++
        positionViewAtBeginning()
        need(0)
    }
    function at(i) {
        var p = pages[Math.floor(i / pageSize)]
        return p ? (p[i % pageSize] || null) : null
    }
    // The page holding row i, if it isn't here or on its way.
    function need(i) {
        if (!method) return
        var n = Math.floor(i / pageSize)
        if (asked[n] || (total >= 0 && n * pageSize >= total)) return
        asked[n] = true
        var gen = generation
        var p = {}
        for (var k in params) p[k] = params[k]
        p.start = n * pageSize
        p.limit = pageSize
        loading = true
        core.call(method, p, function(ok, r) {
            if (gen !== generation) return
            loading = false
            if (!ok) { error = r.message || "Couldn't load this"; asked[n] = false; if (total < 0) total = 0; return }
            var copy = pages
            copy[n] = r.items || []
            pages = copy
            total = r.total !== undefined ? r.total : Math.max(total, n * pageSize + (r.items || []).length)
            version++
        })
    }
    // The ids of the rows loaded around row i (for playing from there).
    function idsAround(i, before, after) {
        var ids = []
        for (var j = Math.max(0, i - before); j < Math.min(Math.max(0, total), i + after); j++) {
            var it = at(j)
            if (it) ids.push(it.id)
            else if (j > i) break
        }
        return ids
    }
}
