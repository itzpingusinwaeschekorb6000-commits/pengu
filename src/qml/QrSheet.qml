import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Pengu

// "My QR code": a friend scans it with Pengu and you are friends. Each code
// works for 10 minutes; a new one comes when half of that is over, so a
// photo of it soon stops working.
Popup {
    id: sheet
    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    padding: 22
    width: Math.min(parent ? parent.width - 32 : 360, 380)

    // Seconds until the shown code is renewed (5 minutes before it expires).
    property int secondsLeft: 0
    property double lastRequest: 0

    function tick() {
        const expires = account.friendCodeExpires
        const left = account.friendLink === "" || isNaN(expires.getTime())
            ? -1 : Math.floor((expires.getTime() - Date.now()) / 1000) - 5 * 60
        secondsLeft = Math.max(0, left)
        // A new code when this one is half used up, or after a failed try.
        if (left <= 0 && Date.now() - lastRequest > 15000) {
            lastRequest = Date.now()
            account.newFriendCode()
        }
    }

    onOpened: { lastRequest = 0; tick() }

    // Once a second for the countdown, every 4 seconds a look whether
    // someone scanned the code.
    Timer { interval: 1000; repeat: true; running: sheet.opened; onTriggered: sheet.tick() }
    Timer { interval: 4000; repeat: true; running: sheet.opened; onTriggered: account.refreshFriends() }
    Connections {
        target: account
        function onNewFriends() { sheet.close() }
        function onFriendCodeChanged() { sheet.tick() }
    }

    // Dark around it, so the light card and the code stand out.
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, 0.7) }

    background: Rectangle {
        radius: Math.min(22, 12 + theme.radius)
        color: "#f4f1ea"
        border.color: Ui.outline
        border.width: 3
    }

    contentItem: ColumnLayout {
        spacing: 10
        Text {
            Layout.alignment: Qt.AlignHCenter
            text: qsTr("My QR code")
            color: Ui.outline
            font.pixelSize: 20
            font.bold: true
        }
        Item {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: Math.min(260, sheet.width - 44)
            Layout.preferredHeight: Layout.preferredWidth
            QrCode {
                anchors.fill: parent
                text: account.friendLink
                background: "#ffffff"
                color: Ui.outline
                opacity: sheet.secondsLeft > 0 ? 1 : 0.25
            }
            BusyIndicator {
                anchors.centerIn: parent
                running: account.friendLink === "" || sheet.secondsLeft === 0
                Material.accent: Ui.outline
            }
        }
        Text {
            Layout.alignment: Qt.AlignHCenter
            text: "@" + account.username
            color: Ui.outline
            font.pixelSize: 17
            font.bold: true
        }
        Text {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: qsTr("Let a friend scan this with Pengu. You become friends right away.")
            color: "#4a4440"
            font.pixelSize: 13
        }
        Text {
            Layout.alignment: Qt.AlignHCenter
            visible: sheet.secondsLeft > 0
            text: qsTr("New code in %1:%2").arg(Math.floor(sheet.secondsLeft / 60)).arg(String(sheet.secondsLeft % 60).padStart(2, "0"))
            color: "#7a726b"
            font.pixelSize: 12
        }
        PillButton {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 4
            text: qsTr("Done")
            fill: Ui.outline
            onClicked: sheet.close()
        }
    }
}
