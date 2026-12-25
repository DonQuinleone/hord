import QtQuick
import QtQuick.Controls.Basic
import Hord

TextField {
    id: field
    required property Settings settings
    required property real unit

    padding: unit * 0.5
    color: settings.colours.text
    placeholderTextColor: settings.colours.soft
    selectionColor: settings.colours.text
    selectedTextColor: settings.colours.ground
    font.pixelSize: unit
    Accessible.name: placeholderText
    background: Rectangle {
        radius: field.unit * 0.3
        color: field.settings.colours.raised
        border {
            width: field.activeFocus ? Math.max(3, field.unit * 0.15) : 2
            color: field.activeFocus ? field.settings.projectColours[0] : field.settings.colours.line
        }
    }
}
