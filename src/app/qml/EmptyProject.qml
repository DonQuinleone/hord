import QtQuick
import Hord

// What a project with no terminals offers in their place.
Column {
    id: choices
    required property Settings settings
    required property real unit
    signal chosen(string id)

    Repeater {
        model: ["new-shell", "new-tool", "hosts", "search"]
        Rectangle {
            id: choice
            required property string modelData
            required property int index
            readonly property string keys: (choices.settings.shortcuts.find(row => row.id === modelData) ?? {}).keys ?? ""
            width: choices.width
            height: choices.unit * 2.4
            radius: choices.unit * 0.3
            color: pointer.hovered ? choices.settings.colours.raised : "transparent"
            Accessible.role: Accessible.Button
            Accessible.name: label.text + ", " + keys
            Accessible.onPressAction: choices.chosen(modelData)
            Text {
                id: label
                anchors { left: parent.left; leftMargin: choices.unit; right: parent.right; rightMargin: choices.unit; verticalCenter: parent.verticalCenter }
                elide: Text.ElideRight
                text: choices.settings.label(choice.modelData)
                color: choices.settings.colours.text
                font { pixelSize: choices.unit; weight: choice.index === 0 ? Font.DemiBold : Font.Normal }
            }
            Text {
                visible: label.implicitWidth + implicitWidth < label.width - choices.unit
                anchors { right: parent.right; rightMargin: choices.unit; verticalCenter: parent.verticalCenter }
                text: choice.index === 0 ? qsTr("Return") : choice.keys
                color: choices.settings.colours.soft
                font.pixelSize: choices.unit
            }
            HoverHandler { id: pointer; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: choices.chosen(choice.modelData) }
        }
    }
}
