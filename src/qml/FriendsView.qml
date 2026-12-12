import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Pengu

// The account and the friends: sign in with a code from an email, pick a
// username, show "My QR code" or scan a friend's.
Flickable {
    id: view
    contentHeight: column.implicitHeight + 40
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}

    // The one card that shows, step by step. "loading": right after signing
    // in on another device the username isn't known yet, which is not the
    // same as having none.
    readonly property string stage: !account.configured ? "unavailable"
        : account.state === Account.SignedOut ? "signedOut"
        : account.state === Account.CodeSent ? "codeSent"
        : !account.usernameKnown ? "loading"
        : account.username === "" ? "pickUsername" : "ready"

    // Esc and Android's back: closes the QR code or a question first.
    function back() {
        if (qrSheet.opened)
            qrSheet.close()
        else if (confirmRemove.opened)
            confirmRemove.close()
        else
            return false
        return true
    }

    component Card: Rectangle {
        default property alias content: inner.data
        Layout.fillWidth: true
        implicitHeight: inner.implicitHeight + 2 * Ui.pad
        radius: Math.min(14, 8 + theme.radius)
        color: Ui.card
        ColumnLayout {
            id: inner
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: Ui.pad
            spacing: 10
        }
    }
    component Title: Text {
        Layout.fillWidth: true
        color: Ui.text
        font.pixelSize: 17
        font.bold: true
        wrapMode: Text.Wrap
    }
    component Hint: Text {
        Layout.fillWidth: true
        color: Ui.dim
        font.pixelSize: 13
        wrapMode: Text.Wrap
    }
    component Field: TextField {
        Layout.fillWidth: true
        enabled: !account.busy
        Material.accent: Ui.green
        font.pixelSize: 16
    }

    ColumnLayout {
        id: column
        width: Math.min(view.width - 36, Ui.contentWidth)
        x: (view.width - width) / 2
        y: 20
        spacing: 12

        // ------------------------------------------------- not set up
        Card {
            visible: view.stage === "unavailable"
            Title { text: qsTr("Friends are coming soon") }
            Hint { text: qsTr("Friends need the Pengu server, and it isn't set up yet. Everything else works as before.") }
        }

        // ------------------------------------------------- signed out
        Card {
            visible: view.stage === "signedOut"
            Title { text: qsTr("Sign in to add friends") }
            Hint { text: qsTr("Enter your email. Pengu sends you a code, no password needed. Your island stays on this device.") }
            Field {
                id: emailField
                placeholderText: qsTr("Email")
                text: account.pendingEmail
                inputMethodHints: Qt.ImhEmailCharactersOnly | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                onAccepted: account.sendCode(text)
            }
            PillButton {
                Layout.alignment: Qt.AlignRight
                text: account.busy ? qsTr("Sending…") : qsTr("Send code")
                fill: Ui.green
                textColor: Ui.outline
                enabled: !account.busy && emailField.text.trim() !== ""
                onClicked: account.sendCode(emailField.text)
            }
        }

        // ------------------------------------------------- code sent
        Card {
            visible: view.stage === "codeSent"
            Title { text: qsTr("Check your email") }
            Hint { text: qsTr("We sent a code to %1. Enter it here.").arg(account.pendingEmail) }
            Field {
                id: codeField
                placeholderText: qsTr("Code")
                inputMethodHints: Qt.ImhDigitsOnly
                maximumLength: 12
                font.letterSpacing: 4
                onAccepted: account.verifyCode(text)
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                PillButton { text: qsTr("Other email"); fill: Ui.cardHi; fontSize: 13; enabled: !account.busy; onClicked: { codeField.clear(); account.changeEmail() } }
                PillButton { text: qsTr("Send again"); fill: Ui.cardHi; fontSize: 13; enabled: !account.busy; onClicked: account.sendCode(account.pendingEmail) }
                Item { Layout.fillWidth: true }
                PillButton {
                    text: qsTr("Sign in")
                    fill: Ui.green
                    textColor: Ui.outline
                    enabled: !account.busy && codeField.text.trim() !== ""
                    onClicked: account.verifyCode(codeField.text)
                }
            }
        }

        // ------------------------------------------------- loading the account
        Card {
            visible: view.stage === "loading"
            Title { text: qsTr("Loading your account…") }
            Hint { text: qsTr("If this takes long, check your internet.") }
            PillButton { Layout.alignment: Qt.AlignRight; text: qsTr("Try again"); fill: Ui.cardHi; onClicked: account.refresh() }
        }

        // ------------------------------------------------- pick a username
        Card {
            visible: view.stage === "pickUsername"
            Title { text: qsTr("Pick your username") }
            Hint { text: qsTr("Your friends see this name. 3 to 20 letters (a–z), digits or _.") }
            Field {
                id: usernameField
                placeholderText: qsTr("Username")
                inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhPreferLowercase | Qt.ImhNoPredictiveText
                maximumLength: 20
                onAccepted: account.chooseUsername(text)
            }
            PillButton {
                Layout.alignment: Qt.AlignRight
                text: qsTr("Save")
                fill: Ui.green
                textColor: Ui.outline
                enabled: !account.busy && usernameField.text.trim() !== ""
                onClicked: account.chooseUsername(usernameField.text)
            }
        }

        // ------------------------------------------------- signed in
        ColumnLayout {
            visible: view.stage === "ready"
            Layout.fillWidth: true
            spacing: 12

            RowLayout {
                spacing: 12
                Image { source: "qrc:/sprites/penguin_head.svg"; Layout.preferredWidth: 40; Layout.preferredHeight: 40; sourceSize: Qt.size(80, 80) }
                ColumnLayout {
                    spacing: 0
                    Text { text: "@" + account.username; color: Ui.text; font.pixelSize: 22; font.bold: true }
                    Text { text: account.email; color: Ui.dim; font.pixelSize: 12; elide: Text.ElideRight; Layout.fillWidth: true }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                PillButton {
                    Layout.fillWidth: true
                    implicitHeight: 48
                    text: qsTr("My QR code")
                    fill: Ui.green
                    textColor: Ui.outline
                    fontSize: 16
                    onClicked: qrSheet.open()
                }
                PillButton {
                    visible: scanner.available
                    Layout.fillWidth: true
                    implicitHeight: 48
                    text: qsTr("Scan")
                    fill: Ui.blue
                    fontSize: 16
                    enabled: !account.busy
                    onClicked: scanner.scan()
                }
            }

            Text {
                Layout.topMargin: 10
                text: qsTr("FRIENDS · %1").arg(account.friends.length)
                color: Ui.dim
                font.pixelSize: 11
                font.bold: true
                font.letterSpacing: 1
            }

            Card {
                visible: account.friends.length === 0
                Hint {
                    text: scanner.available
                        ? qsTr("No friends yet. Meet a friend, tap \"My QR code\" and let them scan it with Pengu, or scan theirs.")
                        : qsTr("No friends yet. Open \"My QR code\" and let a friend scan it with Pengu on their phone.")
                }
            }

            Rectangle {
                visible: account.friends.length > 0
                Layout.fillWidth: true
                implicitHeight: friendList.implicitHeight
                radius: Math.min(14, 8 + theme.radius)
                color: Ui.card
                ColumnLayout {
                    id: friendList
                    anchors.left: parent.left
                    anchors.right: parent.right
                    spacing: 0
                    Repeater {
                        model: account.friends
                        RowLayout {
                            required property var modelData
                            required property int index
                            Layout.fillWidth: true
                            Layout.preferredHeight: 56
                            Layout.leftMargin: Ui.pad
                            Layout.rightMargin: 8
                            spacing: 12
                            Image { source: "qrc:/sprites/penguin_head.svg"; Layout.preferredWidth: 26; Layout.preferredHeight: 26; sourceSize: Qt.size(52, 52) }
                            Text {
                                Layout.fillWidth: true
                                text: modelData.username
                                color: Ui.text
                                font.pixelSize: 15
                                font.bold: true
                                elide: Text.ElideRight
                            }
                            CircleButton {
                                width: 32
                                symbol: "close"
                                fill: "transparent"
                                glyphColor: Ui.dim
                                tooltip: qsTr("Remove friend")
                                onClicked: { confirmRemove.friend = modelData; confirmRemove.open() }
                            }
                        }
                    }
                }
            }
        }
    }

    QrSheet { id: qrSheet }

    Dialog {
        id: confirmRemove
        property var friend: ({})
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        title: qsTr("Remove %1?").arg(friend.username || "")
        Material.roundedScale: theme.radius
        Label {
            width: 280
            wrapMode: Text.Wrap
            text: qsTr("You stop being friends on both sides. You can add each other again with the QR code.")
        }
        standardButtons: Dialog.Cancel | Dialog.Ok
        onAccepted: account.removeFriend(friend.id)
    }

    Connections {
        target: scanner
        function onScanned(text) { account.addFriend(text) }
        function onFailed() { window.toast(qsTr("The scanner couldn't start. Try again in a moment."), true) }
    }
}
