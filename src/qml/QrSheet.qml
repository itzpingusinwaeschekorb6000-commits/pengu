import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Pengu

Popup {
    id: sheet
    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    padding: 22
    width: Math.min(parent ? parent.width - 32 : 360, 380)

    readonly property int secondsLeft: account.friendCodeSecondsLeft

    onOpened: account.showFriendCode()
    onClosed: account.hideFriendCode()

    Connections {
        target: account
        function onNewFriends() { sheet.close() }
        function onChanged() {
            if (account.state !== Account.SignedIn)
                sheet.close()
        }
    }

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
