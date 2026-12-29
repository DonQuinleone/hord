import QtQuick
import QtQuick.Controls.Basic
import Hord

// An item of a menu drawn in the colours of the theme.
MenuItem {
    id: entry
    required property Settings settings
    required property real unit
    property string keys
    property color swatch: "transparent"
    width: parent?.width ?? implicitWidth
    implicitWidth: name.implicitWidth + hint.implicitWidth + entry.unit * 4.4
    implicitHeight: entry.unit * 2
    arrow: null
    indicator: null
    contentItem: Item {
        Text {
            id: name
            x: entry.unit * 0.4
            anchors.verticalCenter: parent.verticalCenter
            text: entry.text
            color: !entry.enabled ? entry.settings.colours.soft : entry.highlighted ? entry.settings.colours.ground : entry.settings.colours.text
            font.pixelSize: entry.unit
        }
        Rectangle {
            visible: entry.swatch.a > 0
            x: name.x + name.implicitWidth + entry.unit * 0.8
            anchors.verticalCenter: parent.verticalCenter
            width: entry.unit * 0.55
            height: entry.unit * 1.25
            radius: entry.unit * 0.12
            color: entry.swatch
        }
        Text {
            id: hint
            anchors { right: parent.right; rightMargin: entry.unit * 0.4; verticalCenter: parent.verticalCenter }
            text: entry.subMenu ? "›" : entry.keys
            color: entry.highlighted ? name.color : entry.settings.colours.soft
            font.pixelSize: entry.unit
        }
    }
    background: Rectangle { color: entry.highlighted ? entry.settings.colours.text : "transparent" }
}
