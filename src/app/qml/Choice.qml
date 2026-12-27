import QtQuick
import Hord

// One of several, chosen with the arrow keys. Tab goes past the whole group.
Flow {
    id: group
    required property Settings settings
    required property real unit
    required property string title
    required property string value
    // [value, label, icon] for each
    required property var options
    signal picked(string value)

    spacing: unit * 0.6
    Accessible.role: Accessible.Grouping
    Accessible.name: title

    function step(from, by) {
        const next = (from + by + options.length) % options.length;
        picked(options[next][0]);
        buttons.itemAt(next).forceActiveFocus(Qt.TabFocusReason);
    }
    Repeater {
        id: buttons
        model: group.options
        PushButton {
            required property var modelData
            required property int index
            settings: group.settings
            unit: group.unit
            text: modelData[1]
            symbol: modelData[2] ?? ""
            chosen: group.value === modelData[0]
            activeFocusOnTab: chosen || activeFocus
            onClicked: group.picked(modelData[0])
            Keys.onRightPressed: group.step(index, 1)
            Keys.onDownPressed: group.step(index, 1)
            Keys.onLeftPressed: group.step(index, -1)
            Keys.onUpPressed: group.step(index, -1)
            Accessible.role: Accessible.RadioButton
            Accessible.name: text
            Accessible.checked: chosen
        }
    }
}
