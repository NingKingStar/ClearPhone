import QtQuick

Canvas {
    id: glyph

    property string icon: "recents"
    property color glyphColor: "#C5CCD8"
    property real glyphWidth: 1.6

    width: 24
    height: 20
    antialiasing: true

    onIconChanged: requestPaint()
    onGlyphColorChanged: requestPaint()
    onGlyphWidthChanged: requestPaint()

    onPaint: {
        const ctx = getContext("2d")
        const sx = width / 24
        const sy = height / 20
        ctx.reset()
        ctx.scale(sx, sy)
        ctx.strokeStyle = glyphColor
        ctx.fillStyle = glyphColor
        ctx.lineWidth = glyphWidth
        ctx.lineCap = "round"
        ctx.lineJoin = "round"

        if (icon === "speaker") {
            ctx.beginPath()
            ctx.moveTo(3, 7)
            ctx.lineTo(7, 7)
            ctx.lineTo(13, 2)
            ctx.lineTo(13, 18)
            ctx.lineTo(7, 13)
            ctx.lineTo(3, 13)
            ctx.closePath()
            ctx.stroke()
            for (let radius of [6, 10]) {
                ctx.beginPath()
                ctx.arc(12, 10, radius, -0.65, 0.65)
                ctx.stroke()
            }
        } else if (icon === "recents") {
            ctx.strokeRect(5.5, 4.5, 13, 11)
        } else if (icon === "home") {
            ctx.beginPath()
            ctx.arc(12, 10, 5.6, 0, Math.PI * 2)
            ctx.stroke()
        } else if (icon === "back") {
            ctx.beginPath()
            ctx.moveTo(15, 4.5)
            ctx.lineTo(9, 10)
            ctx.lineTo(15, 15.5)
            ctx.stroke()
        } else if (icon === "window" || icon === "monitor") {
            ctx.beginPath()
            ctx.moveTo(4, 5)
            ctx.lineTo(20, 5)
            ctx.moveTo(4, 5)
            ctx.lineTo(4, 15)
            ctx.lineTo(20, 15)
            ctx.lineTo(20, 5)
            ctx.moveTo(9, 17.5)
            ctx.lineTo(15, 17.5)
            ctx.stroke()
        } else if (icon === "minimize") {
            ctx.beginPath()
            ctx.moveTo(6, 10)
            ctx.lineTo(18, 10)
            ctx.stroke()
        } else if (icon === "maximize") {
            ctx.strokeRect(6.5, 4.5, 11, 11)
        } else if (icon === "restore") {
            ctx.strokeRect(8, 6, 9, 9)
            ctx.beginPath()
            ctx.moveTo(6, 14)
            ctx.lineTo(6, 4)
            ctx.lineTo(16, 4)
            ctx.stroke()
        } else if (icon === "close") {
            ctx.beginPath()
            ctx.moveTo(7, 5)
            ctx.lineTo(17, 15)
            ctx.moveTo(17, 5)
            ctx.lineTo(7, 15)
            ctx.stroke()
        } else if (icon === "tray") {
            ctx.beginPath()
            ctx.moveTo(5, 14)
            ctx.lineTo(19, 14)
            ctx.moveTo(7, 8)
            ctx.lineTo(12, 3)
            ctx.lineTo(17, 8)
            ctx.moveTo(12, 3)
            ctx.lineTo(12, 12)
            ctx.stroke()
        } else if (icon === "phone") {
            ctx.beginPath()
            ctx.moveTo(9.5, 2.5)
            ctx.lineTo(14.5, 2.5)
            ctx.quadraticCurveTo(16.5, 2.5, 16.5, 4.5)
            ctx.lineTo(16.5, 15.5)
            ctx.quadraticCurveTo(16.5, 17.5, 14.5, 17.5)
            ctx.lineTo(9.5, 17.5)
            ctx.quadraticCurveTo(7.5, 17.5, 7.5, 15.5)
            ctx.lineTo(7.5, 4.5)
            ctx.quadraticCurveTo(7.5, 2.5, 9.5, 2.5)
            ctx.closePath()
            ctx.moveTo(10.5, 15)
            ctx.lineTo(13.5, 15)
            ctx.stroke()
        }
    }
}
