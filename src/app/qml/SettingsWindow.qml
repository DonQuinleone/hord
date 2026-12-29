import QtCore
import QtQuick
import QtQuick.Dialogs
import Hord

// Draws the pages of Preferences.
Window {
    id: window
    required property Settings settings
    required property Workspace workspace
    required property Preferences preferences
    required property Switcher switcher
    required property real unit

    property string page: preferences.pages[0].id
    readonly property var shown: preferences.pages.find(entry => entry.id === page) ?? preferences.pages[0]
    // The tab of a page that has them. Items that name none are on the first.
    property string tab
    readonly property var items: shown.items.filter(item => !shown.tabs.length || (item.tab || shown.tabs[0].id) === tab)
    onShownChanged: tab = shown.tabs[0]?.id ?? ""
    Component.onCompleted: {
        tab = shown.tabs[0]?.id ?? "";
        width = Math.min(unit * 52, Screen.desktopAvailableWidth * 0.9);
        height = Math.min(unit * 48, Screen.desktopAvailableHeight * 0.9);
    }
    // Goes up with every change, so that what is on screen is read again.
    property int revision

    title: shown.title
    color: settings.colours.ground
    transientParent: null

    Surround { window: window; settings: window.settings }

    Connections {
        target: window.preferences
        function onChanged() { ++window.revision; }
    }
    // Takes a page, or a tab of one.
    function open(at) {
        const wanted = preferences.pages.find(entry => entry.id === at || entry.tabs.some(tab => tab.id === at));
        if (wanted) {
            page = wanted.id;
            if (wanted.id !== at)
                tab = at;
        }
        show();
        raise();
        requestActivate();
        if (at === "keyboard")
            form.shortcuts?.focusFirst();
        else if (wanted && wanted.id !== at)
            parts.itemAt(shown.tabs.findIndex(entry => entry.id === tab)).forceActiveFocus();
        else
            tabs.itemAt(preferences.pages.findIndex(entry => entry.id === page)).forceActiveFocus();
    }
    onActiveFocusItemChanged: {
        const item = activeFocusItem;
        for (let up = item?.parent; up; up = up.parent) {
            if (up !== form)
                continue;
            const y = item.mapToItem(form, 0, 0).y;
            if (y < view.contentY)
                view.contentY = Math.max(0, y - unit * 2);
            else if (y + item.height > view.contentY + view.height)
                view.contentY = Math.min(view.contentHeight - view.height, y + item.height - view.height + unit * 2);
            return;
        }
    }

    component Label: Text {
        height: window.unit * 2
        verticalAlignment: Text.AlignVCenter
        textFormat: Text.PlainText
        elide: Text.ElideMiddle
        color: window.settings.colours.text
        font.pixelSize: window.unit
    }
    component Press: PushButton {
        settings: window.settings
        unit: window.unit
    }

    // One of a row of tabs. The arrow keys go along the row.
    component Tab: Rectangle {
        id: tab
        required property var modelData
        required property int index
        required property Repeater among
        required property bool current
        // Otherwise the one that is open is underlined.
        property bool filled: true
        signal chosen()
        readonly property color ink: current && filled ? window.settings.colours.ground : window.settings.colours.text
        function step(by) {
            const next = among.itemAt((index + by + among.count) % among.count);
            next.chosen();
            next.forceActiveFocus();
        }
        radius: window.unit * 0.4
        color: current && filled ? window.settings.colours.text : "transparent"
        activeFocusOnTab: current || activeFocus
        Keys.onRightPressed: step(1)
        Keys.onLeftPressed: step(-1)
        Accessible.role: Accessible.PageTab
        Accessible.name: modelData.title
        Accessible.selected: current
        Rectangle {
            visible: tab.activeFocus
            anchors { fill: parent; margins: 3 }
            radius: parent.radius - 3
            color: "transparent"
            border { width: Math.max(2, window.unit * 0.12); color: tab.ink }
        }
        Rectangle {
            visible: tab.current && !tab.filled
            anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter }
            width: parent.width - window.unit * 1.2
            height: Math.max(3, window.unit * 0.2)
            color: tab.ink
        }
        TapHandler { onTapped: { tab.chosen(); tab.forceActiveFocus(); } }
    }

    // The same colour as the title bar, so that the two read as one.
    Item {
        id: bar
        width: parent.width
        height: row.height + window.unit * 1.1
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 2; color: window.settings.colours.line }
        Flow {
            id: row
            // Centred while everything fits on one line.
            readonly property real wanted: Array.from({ length: tabs.count }, (_, i) => tabs.itemAt(i)?.width ?? 0).reduce((sum, width) => sum + width + spacing, -spacing)
            x: Math.max(window.unit * 0.5, (parent.width - wanted) / 2)
            y: window.unit * 0.5
            width: parent.width - x * 2 + 1
            spacing: window.unit * 0.3
            Accessible.role: Accessible.PageTabList
            Accessible.name: qsTr("Settings")
            Repeater {
                id: tabs
                model: window.preferences.pages
                delegate: Tab {
                    id: tab
                    among: tabs
                    current: modelData.id === window.page
                    onChosen: window.page = modelData.id
                    width: Math.max(name.width, window.unit * 2) + window.unit * 1.2
                    height: window.unit * 3.6
                    Icon {
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: window.unit * 0.55
                        width: window.unit * 1.3
                        height: width
                        name: tab.modelData.id
                        colour: tab.ink
                    }
                    Text {
                        id: name
                        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: window.unit * 0.4 }
                        text: tab.modelData.title
                        color: tab.ink
                        font { pixelSize: window.unit * 0.9; weight: tab.current ? Font.DemiBold : Font.Normal }
                    }
                }
            }
        }
    }
    Flow {
        id: within
        visible: window.shown.tabs.length
        anchors { top: bar.bottom; topMargin: window.unit; horizontalCenter: parent.horizontalCenter }
        readonly property real wanted: Array.from({ length: parts.count }, (_, i) => parts.itemAt(i)?.width ?? 0).reduce((sum, width) => sum + width + spacing, -spacing)
        width: Math.min(wanted, parent.width - window.unit * 2) + 1
        height: visible ? implicitHeight : 0
        spacing: window.unit * 0.3
        Accessible.role: Accessible.PageTabList
        Accessible.name: window.shown.title
        Repeater {
            id: parts
            model: window.shown.tabs
            delegate: Tab {
                id: part
                among: parts
                filled: false
                current: modelData.id === window.tab
                onChosen: window.tab = modelData.id
                width: label.width + window.unit * 1.6
                height: window.unit * 2.2
                Text {
                    id: label
                    anchors.centerIn: parent
                    text: part.modelData.title
                    color: part.ink
                    font { pixelSize: window.unit; weight: part.current ? Font.DemiBold : Font.Normal }
                }
            }
        }
    }
    // Made anew for each page that has it, so that it starts at its full size.
    // It gives way when large text leaves the settings themselves little room.
    Item {
        id: sample
        readonly property real room: Math.min(window.height * 0.28, window.height - within.y - within.height - window.unit * 14)
        readonly property bool fits: room > window.unit * 4
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: preview.active ? Math.min(preview.implicitHeight, room) + window.unit * 2.4 : 0
        Rectangle { visible: preview.active; width: parent.width; height: 2; color: window.settings.colours.line }
        Loader {
            id: preview
            active: window.shown.preview && sample.fits
            anchors { fill: parent; margins: window.unit * 1.2 }
            sourceComponent: SettingsPreview {
                settings: window.settings
                workspace: window.workspace
                unit: window.unit
            }
        }
    }
    Flickable {
        id: view
        anchors { left: parent.left; right: parent.right; top: within.bottom; bottom: sample.top; margins: window.unit * 1.2; topMargin: window.unit }
        contentHeight: form.height
        // Leaves room for the outline around whatever has the focus.
        leftMargin: window.unit * 0.4
        topMargin: window.unit * 0.4
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        Column {
            id: form
            property Item shortcuts
            // With large text, each label goes above its control.
            readonly property bool narrow: width < window.unit * 34
            // Whether any control has a label beside it to line up with.
            readonly property bool columns: window.items.some(item => [Preferences.Choice, Preferences.Looks, Preferences.Picker, Preferences.Number].includes(item.kind))
            readonly property real labelWidth: width * 0.34
            width: view.width - window.unit * 0.8
            spacing: window.unit
            Repeater {
                model: window.items
                onModelChanged: view.contentY = -view.topMargin
                delegate: Item {
                    id: entry
                    required property var modelData
                    required property int index
                    readonly property bool wide: modelData.kind === Preferences.List || modelData.kind === Preferences.Shortcuts
                    readonly property bool named: !wide && modelData.kind !== Preferences.Switch && modelData.kind !== Preferences.Button
                    readonly property bool above: named && form.narrow
                    // A button after a list belongs with it.
                    readonly property bool listed: modelData.kind === Preferences.Button && window.items[index - 1]?.kind === Preferences.List
                    readonly property bool indented: !wide && !listed && !form.narrow && form.columns
                    // One that goes on the same line as this.
                    readonly property var beside: window.items[index + 1]?.beside ? window.items[index + 1] : null
                    visible: !modelData.beside && (window.revision, window.preferences.applies(modelData.id))
                    width: form.width
                    height: line.y + line.height
                    Label {
                        visible: entry.named
                        width: entry.above ? parent.width : form.labelWidth - window.unit
                        horizontalAlignment: entry.above ? Text.AlignLeft : Text.AlignRight
                        font.weight: Font.DemiBold
                        text: entry.modelData.title
                    }
                    Flow {
                        id: line
                        x: entry.indented ? form.labelWidth : 0
                        y: entry.above ? window.unit * 2.2 : 0
                        width: parent.width - x
                        spacing: window.unit
                        Loader {
                            width: entry.beside ? implicitWidth : line.width
                            readonly property var item: entry.modelData
                            sourceComponent: window.control(item.kind)
                        }
                        Label {
                            visible: entry.beside
                            leftPadding: window.unit
                            font.weight: Font.DemiBold
                            text: entry.beside?.title ?? ""
                        }
                        Loader {
                            active: entry.beside
                            readonly property var item: entry.beside
                            sourceComponent: active ? window.control(item.kind) : null
                        }
                    }
                }
            }
        }
    }
    function control(kind) {
        return ({
                [Preferences.Switch]: toggle,
                [Preferences.Choice]: choice,
                [Preferences.Looks]: looks,
                [Preferences.Picker]: opener,
                [Preferences.Number]: number,
                [Preferences.Button]: button,
                [Preferences.List]: rows,
                [Preferences.Shortcuts]: shortcuts
            })[kind];
    }
    Shortcut { sequences: [StandardKey.Cancel]; enabled: !picker.visible; onActivated: window.close() }

    function read(id) { return revision, preferences.value(id); }

    Component {
        id: toggle
        Item {
            id: check
            readonly property bool on: window.read(item.id)
            implicitHeight: Math.max(window.unit * 2, words.height)
            activeFocusOnTab: true
            function flip() { window.preferences.set(item.id, !on); }
            Keys.onSpacePressed: flip()
            Keys.onReturnPressed: flip()
            Accessible.role: Accessible.CheckBox
            Accessible.name: item.title
            Accessible.checked: on
            Accessible.onPressAction: flip()
            Rectangle {
                id: box
                y: (window.unit * 2 - height) / 2
                width: window.unit * 1.3
                height: width
                radius: window.unit * 0.25
                color: check.on ? window.settings.colours.text : window.settings.colours.raised
                border { width: 2; color: check.on ? window.settings.colours.text : window.settings.colours.line }
                Text { visible: check.on; anchors.centerIn: parent; text: "✓"; color: window.settings.colours.ground; font { pixelSize: window.unit; weight: Font.Bold } }
                Rectangle {
                    visible: check.activeFocus
                    anchors { fill: parent; margins: -window.unit * 0.3 }
                    radius: window.unit * 0.5
                    color: "transparent"
                    border { width: Math.max(2, window.unit * 0.15); color: window.settings.projectColours[0] }
                }
            }
            Label {
                id: words
                anchors { left: box.right; leftMargin: window.unit * 0.7; right: parent.right }
                height: Math.max(window.unit * 2, implicitHeight)
                wrapMode: Text.Wrap
                elide: Text.ElideNone
                text: item.title
            }
            TapHandler { onTapped: { check.forceActiveFocus(); check.flip(); } }
        }
    }
    Component {
        id: choice
        Choice {
            settings: window.settings
            unit: window.unit
            title: item.title
            value: window.read(item.id)
            options: (window.revision, window.preferences.options(item.id))
            onPicked: value => window.preferences.set(item.id, value)
        }
    }
    Component {
        id: opener
        Item {
            implicitWidth: press.width
            implicitHeight: press.height
            Press {
                id: press
                text: window.read(item.id)
                Accessible.name: item.title + ", " + text
                onClicked: { picker.opener = this; picker.search(item.id, []); }
            }
        }
    }
    Component {
        id: number
        Row {
            spacing: window.unit * 0.6
            readonly property real value: window.read(item.id)
            function step(by) { window.preferences.set(item.id, Math.min(item.most, Math.max(item.least, value + by * item.step))); }
            Press { text: "−"; Accessible.name: qsTr("%1, smaller").arg(item.title); onClicked: parent.step(-1) }
            Label { text: parent.value; width: window.unit * 3; horizontalAlignment: Text.AlignHCenter }
            Press { text: "+"; Accessible.name: qsTr("%1, bigger").arg(item.title); onClicked: parent.step(1) }
        }
    }
    // A window in the colours of the dark or the light theme.
    component Picture: Rectangle {
        id: picture
        required property bool dark
        readonly property var look: (window.revision, window.settings.look(dark))
        readonly property real dot: height / 10
        color: look.ground
        Rectangle {
            width: parent.width * 0.3
            height: parent.height
            color: picture.look.panel
            Column {
                x: picture.dot
                y: picture.dot
                spacing: picture.dot * 0.7
                Repeater {
                    model: 3
                    Rectangle {
                        required property int index
                        width: picture.width * 0.3 - picture.dot * 2
                        height: picture.dot
                        radius: picture.dot * 0.25
                        color: index ? picture.look.line : picture.look.projects[0]
                    }
                }
            }
        }
        Column {
            x: picture.width * 0.3 + picture.dot * 1.2
            y: picture.dot * 1.2
            spacing: picture.dot * 0.8
            Repeater {
                model: [0.5, 0.36, 0.44, 0.16]
                Rectangle {
                    required property real modelData
                    required property int index
                    width: picture.width * 0.7 * modelData
                    height: picture.dot * 0.7
                    color: index % 3 ? picture.look.soft : picture.look.text
                }
            }
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: picture.dot * 1.6
            color: picture.look.panel
        }
    }
    Component {
        id: looks
        Flow {
            id: group
            readonly property string value: window.read(item.id)
            readonly property var options: window.preferences.options(item.id)
            spacing: window.unit
            Accessible.role: Accessible.Grouping
            Accessible.name: item.title
            function step(from, by) {
                const next = (from + by + options.length) % options.length;
                window.preferences.set(item.id, options[next][0]);
                tiles.itemAt(next).forceActiveFocus(Qt.TabFocusReason);
            }
            Repeater {
                id: tiles
                model: group.options
                Item {
                    id: tile
                    required property var modelData
                    required property int index
                    readonly property bool chosen: group.value === modelData[0]
                    width: window.unit * 8.5
                    height: frame.height + window.unit * 2
                    activeFocusOnTab: chosen || activeFocus
                    Keys.onRightPressed: group.step(index, 1)
                    Keys.onLeftPressed: group.step(index, -1)
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData[1]
                    Accessible.checked: chosen
                    Accessible.onPressAction: window.preferences.set(item.id, modelData[0])
                    Rectangle {
                        visible: tile.activeFocus
                        anchors { fill: frame; margins: -window.unit * 0.3 }
                        radius: window.unit * 0.55
                        color: "transparent"
                        border { width: Math.max(2, window.unit * 0.15); color: window.settings.projectColours[0] }
                    }
                    Rectangle {
                        id: frame
                        width: parent.width
                        height: width * 0.62
                        radius: window.unit * 0.3
                        color: tile.chosen ? window.settings.colours.text : window.settings.colours.line
                        readonly property real edge: tile.chosen ? Math.max(3, window.unit * 0.2) : 2
                        Item {
                            anchors { fill: parent; margins: frame.edge }
                            clip: true
                            Picture { anchors.fill: parent; dark: tile.modelData[0] === "dark" }
                            // Follow system: half of each.
                            Item {
                                visible: tile.modelData[0] === "system"
                                x: parent.width / 2
                                width: parent.width / 2
                                height: parent.height
                                clip: true
                                Picture { x: -parent.x; width: parent.width * 2; height: parent.height; dark: true }
                            }
                        }
                    }
                    Label {
                        anchors { top: frame.bottom; horizontalCenter: parent.horizontalCenter }
                        width: Math.min(implicitWidth, parent.width)
                        text: tile.modelData[1]
                        font.weight: tile.chosen ? Font.DemiBold : Font.Normal
                    }
                    TapHandler { onTapped: { tile.forceActiveFocus(); window.preferences.set(item.id, tile.modelData[0]); } }
                }
            }
        }
    }
    Component {
        id: button
        Item {
            implicitHeight: press.height
            Press { id: press; text: item.title; onClicked: window.preferences.set(item.id, true) }
        }
    }
    Component {
        id: rows
        Column {
            id: list
            readonly property var entry: item
            readonly property var ways: (window.revision, window.preferences.ways(entry.id))
            // The kind of row being added, when there are several.
            property var way: null
            spacing: window.unit * 0.6
            Label { width: parent.width; text: list.entry.title; font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
            readonly property int count: all.count
            Repeater {
                id: all
                model: (window.revision, window.preferences.rows(list.entry.id))
                delegate: Item {
                    id: row
                    required property var modelData
                    required property int index
                    width: parent.width
                    height: Math.max(window.unit * 2.4, detail.y + detail.height + window.unit * 0.4)
                    readonly property real start: symbol.visible ? window.unit * 2 : 0
                    readonly property real room: (moves.visible ? moves.x - window.unit : remove.visible ? remove.x - window.unit : width) - start
                    // The detail goes beneath the name where both don't fit on one line.
                    readonly property bool stacked: title.implicitWidth + window.unit + detail.implicitWidth > room
                    Icon {
                        id: symbol
                        visible: name
                        y: (window.unit * 2 - height) / 2
                        width: window.unit * 1.3
                        height: width
                        name: row.modelData.icon
                        colour: window.settings.colours.text
                    }
                    Label { id: title; x: row.start; width: Math.min(implicitWidth, row.room); text: row.modelData.name }
                    Label {
                        id: detail
                        x: row.start + (row.stacked ? 0 : row.room - width)
                        y: row.stacked ? title.height : 0
                        width: Math.min(implicitWidth, row.room)
                        height: row.stacked ? implicitHeight : Math.max(window.unit * 2, implicitHeight)
                        wrapMode: Text.Wrap
                        elide: Text.ElideNone
                        text: row.modelData.detail
                        color: window.settings.colours.soft
                    }
                    Row {
                        id: moves
                        visible: list.entry.moves
                        anchors { right: remove.left; rightMargin: window.unit * 0.6 }
                        spacing: window.unit * 0.6
                        Press {
                            text: "↑"
                            enabled: row.index > 0
                            Accessible.name: qsTr("Move %1 up").arg(row.modelData.name)
                            onClicked: window.preferences.move(list.entry.id, row.index, row.index - 1)
                        }
                        Press {
                            text: "↓"
                            enabled: row.index < list.count - 1
                            Accessible.name: qsTr("Move %1 down").arg(row.modelData.name)
                            onClicked: window.preferences.move(list.entry.id, row.index, row.index + 1)
                        }
                    }
                    Press {
                        id: remove
                        visible: list.entry.removes
                        anchors.right: parent.right
                        text: qsTr("Remove")
                        Accessible.name: qsTr("Remove %1").arg(row.modelData.name)
                        onClicked: window.preferences.remove(list.entry.id, row.index)
                    }
                }
            }
            Press {
                id: adding
                visible: list.ways.length
                text: qsTr("Add…")
                Accessible.name: qsTr("Add to %1").arg(list.entry.title)
                onClicked: kinds.popup(adding, 0, adding.height)
                MenuSheet {
                    id: kinds
                    settings: window.settings
                    unit: window.unit
                    // A kind with fields takes the keys to its first field; otherwise they come back here.
                    onClosed: {
                        if (!list.way)
                            adding.forceActiveFocus();
                    }
                    Instantiator {
                        model: list.ways
                        delegate: MenuEntry {
                            required property var modelData
                            settings: window.settings
                            unit: window.unit
                            text: modelData.title + (modelData.fields.length ? "…" : "")
                            // Adding changes the kinds, and with them this entry, so the menu closes first.
                            onTriggered: {
                                const way = modelData;
                                kinds.close();
                                Qt.callLater(() => list.choose(way));
                            }
                        }
                        onObjectAdded: (index, entry) => kinds.insertItem(index, entry)
                        onObjectRemoved: (index, entry) => kinds.removeItem(entry)
                    }
                }
            }
            Repeater {
                id: fields
                model: list.way ? list.way.fields : list.entry.fields
                delegate: Field {
                    required property string modelData
                    settings: window.settings
                    unit: window.unit
                    width: parent.width
                    placeholderText: modelData
                    onAccepted: list.add()
                }
            }
            Row {
                visible: list.way?.path ?? false
                spacing: window.unit * 0.6
                Press {
                    objectName: "pickFolder"
                    text: qsTr("Folder…")
                    onClicked: folders.open()
                }
                Press {
                    objectName: "pickFile"
                    text: qsTr("File…")
                    onClicked: files.open()
                }
                FolderDialog {
                    id: folders
                    objectName: "folderPicker"
                    currentFolder: StandardPaths.writableLocation(StandardPaths.HomeLocation)
                    onAccepted: list.addPath(selectedFolder)
                }
                FileDialog {
                    id: files
                    objectName: "filePicker"
                    currentFolder: StandardPaths.writableLocation(StandardPaths.HomeLocation)
                    onAccepted: list.addPath(selectedFile)
                }
            }
            function addPath(url) {
                fields.itemAt(0).text = window.preferences.homeRelative(url);
                add();
                (problem.text ? fields.itemAt(0) : adding).forceActiveFocus();
            }
            function choose(chosen) {
                way = chosen;
                if (!chosen.fields.length)
                    return add();
                fields.itemAt(0).forceActiveFocus();
            }
            function add() {
                const entries = Array.from({ length: fields.count }, (_, i) => fields.itemAt(i));
                const values = entries.map(field => field.text);
                problem.text = window.preferences.add(list.entry.id, way ? [way.id, ...values] : values);
                if (problem.text)
                    return;
                entries.forEach(field => field.clear());
                way = null;
            }
            Press {
                id: adds
                visible: list.entry.chooses || fields.count > 0
                text: qsTr("Add")
                onClicked: {
                    if (!list.entry.chooses)
                        return list.add();
                    picker.opener = this;
                    picker.search(list.entry.id, []);
                }
            }
            Label {
                id: problem
                visible: text
                width: parent.width
                font.weight: Font.DemiBold
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
        }
    }
    Component {
        id: shortcuts
        ShortcutList {
            settings: window.settings
            unit: window.unit
            height: Math.max(window.unit * 16, view.height - window.unit * (form.narrow ? 7 : 4))
            Component.onCompleted: form.shortcuts = this
        }
    }
    SearchBox {
        id: picker
        property Item opener
        anchors.fill: parent
        settings: window.settings
        switcher: window.switcher
        unit: window.unit
        onClosed: opener?.forceActiveFocus()
    }
}
