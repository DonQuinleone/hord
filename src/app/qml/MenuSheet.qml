import QtQuick
import QtQuick.Controls.Basic
import Hord

// A menu drawn in the colours of the theme, as wide as its widest item.
Menu {
    id: sheet
    required property Settings settings
    required property real unit
    delegate: MenuEntry { settings: sheet.settings; unit: sheet.unit }
    background: Rectangle {
        color: sheet.settings.colours.raised
        border { width: 2; color: sheet.settings.colours.line }
    }
    padding: 2
    function widen() {
        let widest = 0;
        for (let i = 0; i < count; ++i)
            widest = Math.max(widest, itemAt(i).implicitWidth);
        width = widest + 2 * padding;
    }
    onAboutToShow: widen()
}
