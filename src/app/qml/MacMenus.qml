import QtQuick
import Qt.labs.platform
import Hord
import "menus.js" as Menus

MenuBar {
    id: bar
    required property Settings settings
    required property Workspace workspace
    signal chosen(string id)

    readonly property Component menu: Component { Menu {} }
    readonly property Component separator: Component { MenuSeparator {} }
    readonly property Component item: Component {
        MenuItem {
            property string does
            property bool more
            text: bar.settings.label(does) + (more ? "…" : "")
            shortcut: bar.settings.shortcuts, bar.settings.menuShortcut(does)
            // macOS moves these two into the menu named after the app.
            role: does === "settings" ? MenuItem.PreferencesRole : does === "quit" ? MenuItem.QuitRole : MenuItem.NoRole
            onTriggered: bar.chosen(does)
        }
    }
    readonly property Component tools: Component {
        Menu {
            id: list
            title: qsTr("New AI terminal")
            enabled: bar.workspace.toolNames.length > 0
            readonly property Component tool: Component {
                MenuItem {
                    property int index
                    role: MenuItem.NoRole
                    onTriggered: bar.workspace.openToolAt(index)
                }
            }
            function fill() {
                clear();
                bar.workspace.toolNames.forEach((name, index) => addItem(tool.createObject(list, { text: name, index: index })));
            }
            Component.onCompleted: fill()
            readonly property Connections watch: Connections {
                target: bar.workspace
                function onToolsChanged() { list.fill(); }
            }
        }
    }

    Component.onCompleted: Menus.build(bar, bar, { "File": ["settings…", "quit"] })
}
