import QtQuick
import QtQuick.Controls.Basic
import Hord
import "menus.js" as Menus

// The menu bar inside the window, for systems without one of their own.
MenuBar {
    id: bar
    required property Settings settings
    required property Workspace workspace
    required property real unit
    signal chosen(string id)

    background: Rectangle {
        color: bar.settings.colours.panel
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 2
            color: bar.settings.colours.line
        }
    }
    delegate: MenuBarItem {
        id: heading
        padding: bar.unit * 0.45
        leftPadding: bar.unit * 0.7
        rightPadding: leftPadding
        contentItem: Text {
            text: heading.text
            color: heading.highlighted ? bar.settings.colours.ground : bar.settings.colours.text
            font.pixelSize: bar.unit
        }
        background: Rectangle { color: heading.highlighted ? bar.settings.colours.text : "transparent" }
    }

    component Entry: MenuItem {
        id: entry
        property string keys
        width: parent?.width ?? implicitWidth
        implicitWidth: name.implicitWidth + hint.implicitWidth + bar.unit * 4.4
        implicitHeight: bar.unit * 2
        arrow: null
        indicator: null
        contentItem: Item {
            Text {
                id: name
                x: bar.unit * 0.4
                anchors.verticalCenter: parent.verticalCenter
                text: entry.text
                color: entry.highlighted ? bar.settings.colours.ground : bar.settings.colours.text
                font.pixelSize: bar.unit
            }
            Text {
                id: hint
                anchors { right: parent.right; rightMargin: bar.unit * 0.4; verticalCenter: parent.verticalCenter }
                text: entry.subMenu ? "›" : entry.keys
                color: entry.highlighted ? name.color : bar.settings.colours.soft
                font.pixelSize: bar.unit
            }
        }
        background: Rectangle { color: entry.highlighted ? bar.settings.colours.text : "transparent" }
    }
    component Sheet: Menu {
        id: sheet
        delegate: Entry {}
        background: Rectangle {
            color: bar.settings.colours.raised
            border { width: 2; color: bar.settings.colours.line }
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
    readonly property Component menu: Component { Sheet {} }
    readonly property Component separator: Component {
        MenuSeparator {
            padding: bar.unit * 0.3
            contentItem: Rectangle { implicitHeight: 2; color: bar.settings.colours.line }
        }
    }
    readonly property Component item: Component {
        Entry {
            property string does
            property bool more
            text: bar.settings.label(does) + (more ? "…" : "")
            keys: (bar.settings.shortcuts.find(row => row.id === does) ?? {}).keys ?? ""
            // The menu gives the focus back as it closes, so act after that.
            onTriggered: Qt.callLater(bar.chosen, does)
        }
    }
    readonly property Component tools: Component {
        Sheet {
            id: list
            title: qsTr("New AI terminal")
            enabled: bar.workspace.toolNames.length > 0
            readonly property Component tool: Component {
                Entry {
                    property int index
                    onTriggered: bar.workspace.openToolAt(index)
                }
            }
            function fill() {
                while (count)
                    removeItem(itemAt(0));
                bar.workspace.toolNames.forEach((name, index) => addItem(tool.createObject(list.contentItem, { text: name, index: index })));
            }
            Component.onCompleted: fill()
            Connections {
                target: bar.workspace
                function onToolsChanged() { list.fill(); }
            }
        }
    }

    Component.onCompleted: Menus.build(bar, bar, { "File": ["-", "quit"], "Edit": ["-", "settings…"] })
}
