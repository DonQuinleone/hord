import QtQuick
import Hord

Window {
    id: window
    required property Settings settings
    required property real unit
    required property string text

    title: qsTr("Hord guide")
    Component.onCompleted: {
        width = Math.min(unit * 58, Screen.desktopAvailableWidth * 0.9);
        height = Math.min(unit * 46, Screen.desktopAvailableHeight * 0.9);
    }
    color: settings.colours.ground
    transientParent: null

    Surround { window: window; settings: window.settings }

    function open() {
        show();
        raise();
        requestActivate();
        guide.forceActiveFocus();
    }
    function scroll(by) { view.contentY = Math.max(0, Math.min(view.contentHeight - view.height, view.contentY + by)); }

    Flickable {
        id: view
        anchors.fill: parent
        contentHeight: guide.height + 2 * guide.y
        boundsBehavior: Flickable.StopAtBounds
        TextEdit {
            id: guide
            x: window.unit * 1.6
            y: window.unit * 1.4
            width: view.width - 2 * x
            readOnly: true
            textFormat: TextEdit.MarkdownText
            text: window.text
            wrapMode: TextEdit.Wrap
            color: window.settings.colours.text
            selectionColor: color
            selectedTextColor: window.settings.colours.ground
            palette.link: color
            font.pixelSize: window.unit
            onFontChanged: window.settings.spaceOut(textDocument, window.unit)
            Component.onCompleted: window.settings.spaceOut(textDocument, window.unit)
            onLinkActivated: link => Qt.openUrlExternally(link)
            Accessible.role: Accessible.Document
            Accessible.name: window.title
            Keys.onPressed: event => {
                const page = view.height * 0.9;
                const move = { [Qt.Key_Down]: window.unit * 3, [Qt.Key_J]: window.unit * 3, [Qt.Key_Up]: -window.unit * 3, [Qt.Key_K]: -window.unit * 3,
                    [Qt.Key_PageDown]: page, [Qt.Key_Space]: page, [Qt.Key_PageUp]: -page, [Qt.Key_Home]: -Infinity, [Qt.Key_End]: Infinity }[event.key];
                if (move === undefined || event.modifiers & ~Qt.KeypadModifier)
                    return;
                window.scroll(move);
                event.accepted = true;
            }
        }
    }
    Shortcut { sequences: [StandardKey.Cancel]; onActivated: window.close() }
}
