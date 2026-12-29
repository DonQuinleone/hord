import QtQuick
import Hord

// Draws the pages of Preferences where the system has no settings window of its
// own kind.
Window {
    id: window
    required property Settings settings
    required property Preferences preferences
    required property Switcher switcher
    required property real unit

    property string page: preferences.pages[0].id
    readonly property var shown: preferences.pages.find(entry => entry.id === page) ?? preferences.pages[0]
    // Goes up with every change, so that what is on screen is read again.
    property int revision

    title: shown.title
    width: Math.min(unit * 52, Screen.desktopAvailableWidth * 0.9)
    height: Math.min(unit * 38, Screen.desktopAvailableHeight * 0.9)
    color: settings.colours.ground
    transientParent: null

    Surround { window: window; settings: window.settings }

    Connections {
        target: window.preferences
        function onChanged() { ++window.revision; }
    }
    function open(at) {
        if (at)
            page = at;
        show();
        raise();
        requestActivate();
        if (at === "keyboard")
            form.shortcuts?.focusFirst();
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

    Rectangle {
        id: bar
        width: parent.width
        height: row.height + window.unit
        color: window.settings.colours.panel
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
                delegate: Rectangle {
                    id: tab
                    required property var modelData
                    required property int index
                    readonly property bool current: modelData.id === window.page
                    readonly property color ink: current ? window.settings.colours.ground : window.settings.colours.text
                    function step(by) {
                        const next = (index + by + tabs.count) % tabs.count;
                        window.page = window.preferences.pages[next].id;
                        tabs.itemAt(next).forceActiveFocus();
                    }
                    width: Math.max(name.width, window.unit * 2) + window.unit * 1.2
                    height: window.unit * 3.6
                    radius: window.unit * 0.4
                    color: current ? window.settings.colours.text : "transparent"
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
                    TapHandler { onTapped: { window.page = tab.modelData.id; tab.forceActiveFocus(); } }
                }
            }
        }
    }
    Flickable {
        id: view
        anchors { left: parent.left; right: parent.right; top: bar.bottom; bottom: parent.bottom; margins: window.unit * 1.2 }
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
            readonly property bool columns: window.shown.items.some(item => [Preferences.Choice, Preferences.Picker, Preferences.Number].includes(item.kind))
            readonly property real labelWidth: width * 0.34
            width: view.width - window.unit * 0.8
            spacing: window.unit
            Repeater {
                model: window.shown.items
                onModelChanged: view.contentY = -view.topMargin
                delegate: Item {
                    id: entry
                    required property var modelData
                    required property int index
                    readonly property bool wide: modelData.kind === Preferences.List || modelData.kind === Preferences.Shortcuts
                    readonly property bool named: !wide && modelData.kind !== Preferences.Switch && modelData.kind !== Preferences.Button
                    readonly property bool above: named && form.narrow
                    // A button after a list belongs with it.
                    readonly property bool listed: modelData.kind === Preferences.Button && window.shown.items[index - 1]?.kind === Preferences.List
                    readonly property bool indented: !wide && !listed && !form.narrow && form.columns
                    visible: (window.revision, window.preferences.applies(modelData.id))
                    width: form.width
                    height: control.y + control.height
                    Label {
                        visible: entry.named
                        width: entry.above ? parent.width : form.labelWidth - window.unit
                        horizontalAlignment: entry.above ? Text.AlignLeft : Text.AlignRight
                        font.weight: Font.DemiBold
                        text: entry.modelData.title
                    }
                    Loader {
                        id: control
                        x: entry.indented ? form.labelWidth : 0
                        y: entry.above ? window.unit * 2.2 : 0
                        width: parent.width - x
                        readonly property var item: entry.modelData
                        sourceComponent: ({
                                [Preferences.Switch]: toggle,
                                [Preferences.Choice]: choice,
                                [Preferences.Picker]: opener,
                                [Preferences.Number]: number,
                                [Preferences.Button]: button,
                                [Preferences.List]: rows,
                                [Preferences.Shortcuts]: shortcuts,
                                [Preferences.Preview]: preview
                            })[item.kind]
                    }
                }
            }
        }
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
    Component {
        id: preview
        Item {
            implicitHeight: sample.height
            CursorSample {
                id: sample
                settings: window.settings
                width: Math.min(parent.width, implicitWidth)
                height: implicitHeight
            }
            Rectangle {
                anchors { fill: sample; margins: -1 }
                color: "transparent"
                border { width: 1; color: window.settings.colours.line }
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
            Flow {
                width: parent.width
                spacing: window.unit * 0.6
                visible: list.ways.length
                Repeater {
                    model: list.ways
                    delegate: Press {
                        required property var modelData
                        text: "+ " + modelData.title + (modelData.fields.length ? "…" : "")
                        Accessible.name: qsTr("Add %1").arg(modelData.title)
                        onClicked: {
                            list.way = modelData;
                            if (!modelData.fields.length)
                                list.add();
                            else
                                fields.itemAt(0).forceActiveFocus();
                        }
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
