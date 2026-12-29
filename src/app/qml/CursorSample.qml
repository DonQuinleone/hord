import QtQuick
import Hord

// A few lines of a terminal, with the cursor as the settings have it.
CursorPreview {
    id: preview
    clip: true
    Accessible.role: Accessible.Animation
    Accessible.name: qsTr("How the cursor looks")
    Repeater {
        model: preview.lines
        delegate: Text {
            required property string modelData
            required property int index
            x: preview.padding
            y: preview.padding + index * preview.cellHeight
            height: preview.cellHeight
            text: modelData + (index === preview.lines.length - 1 ? "ls".slice(0, preview.typed) : "")
            textFormat: Text.PlainText
            color: preview.ink
            font { family: preview.settings.font; pixelSize: Math.max(1, Math.round(preview.settings.fontSize)); kerning: false }
        }
    }
}
