import QtQuick
import QtQuick.Controls.Basic
import Hord

Button {
    id: button
    required property Settings settings
    required property real unit
    // Filled in for the chosen one of several.
    property bool chosen
    // An icon to show before the text.
    property string symbol
    readonly property color ink: !enabled ? settings.colours.soft : chosen ? settings.colours.ground : settings.colours.text

    padding: unit * 0.45
    leftPadding: unit * 0.9
    rightPadding: leftPadding
    Keys.onReturnPressed: click()
    Keys.onEnterPressed: click()
    contentItem: Row {
        spacing: button.unit * 0.5
        Icon {
            visible: button.symbol
            anchors.verticalCenter: parent.verticalCenter
            width: button.unit * 1.2
            height: width
            name: button.symbol
            colour: button.ink
        }
        Text {
            text: button.text
            textFormat: Text.PlainText
            color: button.ink
            font { pixelSize: button.unit; weight: button.chosen ? Font.DemiBold : Font.Normal }
        }
    }
    background: Rectangle {
        radius: button.unit * 0.3
        color: button.chosen ? button.settings.colours.text : button.settings.colours.raised
        border { width: 2; color: button.chosen ? button.settings.colours.text : button.settings.colours.line }
        Rectangle {
            visible: button.activeFocus
            anchors { fill: parent; margins: -button.unit * 0.3 }
            radius: button.unit * 0.55
            color: "transparent"
            border { width: Math.max(2, button.unit * 0.15); color: button.settings.projectColours[0] }
        }
    }
}
