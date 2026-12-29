import QtQuick
import Hord

Window {
    id: window
    required property Settings settings
    required property real unit

    title: qsTr("About Hord")
    Component.onCompleted: {
        width = Math.min(column.implicitWidth + unit * 5, Screen.desktopAvailableWidth * 0.9);
        height = Math.min(column.implicitHeight + unit * 4, Screen.desktopAvailableHeight * 0.9);
    }
    color: settings.colours.ground
    transientParent: null

    Surround { window: window; settings: window.settings }

    function open() {
        show();
        raise();
        requestActivate();
        source.forceActiveFocus();
    }

    component Line: Text {
        anchors.horizontalCenter: parent.horizontalCenter
        horizontalAlignment: Text.AlignHCenter
        color: window.settings.colours.text
        font.pixelSize: window.unit
        Accessible.role: Accessible.StaticText
        Accessible.name: text
    }
    Column {
        id: column
        anchors.centerIn: parent
        spacing: window.unit * 0.6
        Image {
            anchors.horizontalCenter: parent.horizontalCenter
            source: "qrc:/icon.png"
            width: window.unit * 8
            height: width
            sourceSize: Qt.size(width * Screen.devicePixelRatio, height * Screen.devicePixelRatio)
            Accessible.ignored: true
        }
        Line { text: "Hord"; font { pixelSize: window.unit * 1.8; weight: Font.DemiBold } }
        Line { text: qsTr("Version %1").arg(window.settings.version) }
        Item { width: 1; height: window.unit * 0.4 }
        Repeater {
            model: window.settings.credits
            Line {
                required property string modelData
                text: modelData
                color: window.settings.colours.soft
            }
        }
        Item { width: 1; height: window.unit * 0.4 }
        PushButton {
            id: source
            anchors.horizontalCenter: parent.horizontalCenter
            settings: window.settings
            unit: window.unit
            text: "GitHub"
            onClicked: Qt.openUrlExternally("https://github.com/DonQuinleone/hord")
        }
    }
    Shortcut { sequences: [StandardKey.Cancel]; onActivated: window.close() }
}
