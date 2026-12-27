import QtQuick
import Hord

// The line between two terminals, which can be dragged.
MouseArea {
    id: divider
    required property Settings settings
    required property Workspace workspace
    required property int index
    readonly property var cut: workspace.dividers[index] ?? null
    readonly property bool below: cut?.below ?? false
    readonly property rect room: cut?.room ?? Qt.rect(0, 0, 0, 0)
    readonly property real line: 2
    readonly property real grip: 4
    readonly property real at: Math.round(below ? (room.y + room.height * (cut?.share ?? 0)) * parent.height
                                                : (room.x + room.width * (cut?.share ?? 0)) * parent.width) - line

    visible: cut !== null
    x: below ? room.x * parent.width : at - grip
    y: below ? at - grip : room.y * parent.height
    width: below ? room.width * parent.width : line + 2 * grip
    height: below ? line + 2 * grip : room.height * parent.height
    cursorShape: below ? Qt.SplitVCursor : Qt.SplitHCursor
    onPositionChanged: mouse => {
        const to = mapToItem(parent, mouse.x, mouse.y);
        workspace.moveDivider(index, below ? (to.y / parent.height - room.y) / room.height : (to.x / parent.width - room.x) / room.width);
    }

    Rectangle {
        x: divider.below ? 0 : divider.grip
        y: divider.below ? divider.grip : 0
        width: divider.below ? parent.width : divider.line
        height: divider.below ? divider.line : parent.height
        color: divider.settings.colours.line
    }
}
