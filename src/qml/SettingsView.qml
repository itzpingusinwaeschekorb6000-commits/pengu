import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import Pengu

// Notifications, preferences and account settings.
Flickable {
    id: settings
    contentHeight: column.implicitHeight + 40
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}

    // "Sign in" leads to the Friends tab, where signing in happens.
    signal openFriends()

    component Section: Text {
        Layout.topMargin: 14
        color: Ui.dim
        font.pixelSize: 11
        font.bold: true
        font.letterSpacing: 1
    }
    component Group: Rectangle {
        default property alias rows: inner.data
        Layout.fillWidth: true
        implicitHeight: inner.implicitHeight
        radius: Math.min(14, 8 + theme.radius)
        color: Ui.card
        ColumnLayout { id: inner; anchors.left: parent.left; anchors.right: parent.right; spacing: 0 }
    }

    ColumnLayout {
        id: column
        width: Math.min(settings.width - 36, Ui.contentWidth)
        x: (settings.width - width) / 2
        y: 20
        spacing: 8

        Section { text: qsTr("NOTIFICATIONS") }
        Group {
            SettingRow {
                title: qsTr("Enable Notifications")
                description: !profile.notifications ? qsTr("Disabled")
                    : window.mobile ? qsTr("Enabled. Pengu reminds you even when the app is closed.")
                    : qsTr("Enabled. Pengu sends desktop notifications while it is open.")
                Switch {
                    checked: profile.notifications
                    onToggled: {
                        profile.notifications = checked
                        if (checked)
                            reminders.sendTest()
                    }
                }
            }
            SettingRow {
                // Android denied Pengu's notifications, or they were switched
                // off in the phone's settings: say so and lead there.
                visible: reminders.blocked
                title: qsTr("Blocked by Android")
                description: qsTr("Reminders cannot arrive until you allow Pengu's notifications in Android's settings.")
                descriptionColor: "#f0a35e"
                PillButton { text: qsTr("Allow"); fill: Ui.blue; onClicked: reminders.openSystemSettings() }
            }
            SettingRow {
                title: qsTr("Evening Reminder")
                description: qsTr("%1 will remind you at 20:00 to complete any remaining habits.").arg(profile.penguinName)
                opacity: profile.notifications ? 1 : 0.5
                Switch { checked: profile.eveningReminder; enabled: profile.notifications; onToggled: profile.eveningReminder = checked }
            }
            SettingRow {
                title: qsTr("Morning Reminder")
                description: qsTr("Get some motivation from %1 at 8:00 in the morning.").arg(profile.penguinName)
                opacity: profile.notifications ? 1 : 0.5
                Switch { checked: profile.morningReminder; enabled: profile.notifications; onToggled: profile.morningReminder = checked }
            }
        }

        Section { text: qsTr("PREFERENCES") }
        Group {
            SettingRow {
                title: qsTr("Strict Streaks")
                description: qsTr("Miss a day and the streak is done. No grace period.")
                Switch { checked: profile.strictStreaks; onToggled: profile.strictStreaks = checked }
            }
            SettingRow {
                title: qsTr("Week Starts on Monday")
                description: qsTr("Affects your streak graphs.")
                Switch { checked: profile.weekStartsMonday; onToggled: profile.weekStartsMonday = checked }
            }
        }

        Section { text: qsTr("ACCOUNT") }
        Group {
            SettingRow {
                visible: account.state !== Account.SignedIn
                title: qsTr("Account")
                description: !account.configured ? qsTr("The Pengu server isn't set up yet.")
                    : qsTr("Not signed in. Sign in to add friends.")
                PillButton { visible: account.configured; text: qsTr("Sign in"); fill: Ui.blue; onClicked: settings.openFriends() }
            }
            SettingRow {
                visible: account.state === Account.SignedIn
                title: qsTr("Signed in")
                description: account.email
                PillButton { text: qsTr("Sign out"); fill: Ui.cardHi; enabled: !account.busy; onClicked: account.signOut() }
            }
            SettingRow {
                visible: account.state === Account.SignedIn
                title: qsTr("Username")
                description: account.username !== "" ? "@" + account.username : qsTr("Not chosen yet")
                PillButton {
                    text: qsTr("Change")
                    fill: Ui.blue
                    enabled: !account.busy
                    onClicked: {
                        account.clearError()
                        usernameField.text = account.username
                        usernameDialog.open()
                    }
                }
            }
            SettingRow {
                visible: account.state === Account.SignedIn
                title: qsTr("Delete Account")
                description: qsTr("Removes your account, username and friends from the server. Your island and habits stay on this device.")
                PillButton { text: qsTr("Delete"); fill: Ui.red; enabled: !account.busy; onClicked: confirmDeleteAccount.open() }
            }
            SettingRow {
                title: qsTr("Reset XP & Sardines")
                description: qsTr("Level %1 • %2 XP • %3 sardines", "", Math.abs(profile.fish)).arg(profile.level).arg(profile.xp).arg(profile.fish)
                PillButton { text: qsTr("Reset"); fill: Ui.red; onClicked: confirmReset.open() }
            }
        }

        Section { text: qsTr("APP") }
        Group {
            SettingRow {
                title: qsTr("Version %1").arg(updater.version)
                description: !updater.supported ? qsTr("Updates are installed with git and bin/install in this build.")
                    : updater.state === "checking" ? qsTr("Checking for updates…")
                    : updater.state === "current" ? qsTr("Pengu is up to date.")
                    : updater.state === "available" ? qsTr("Version %1 is ready.").arg(updater.latestVersion)
                    : updater.state === "downloading" ? qsTr("Downloading update… %1%").arg(Math.round(updater.progress * 100))
                    : updater.state === "installing" ? qsTr("Installing update…")
                    : updater.state === "restart" ? qsTr("Restart Pengu to use version %1.").arg(updater.latestVersion)
                    : updater.error !== "" ? updater.error
                    : qsTr("Pengu looks for updates by itself.")
                PillButton {
                    visible: updater.supported
                    enabled: updater.state !== "checking" && updater.state !== "downloading" && updater.state !== "installing"
                    text: updater.state === "available" || updater.state === "error" ? qsTr("Update now")
                        : updater.state === "restart" ? qsTr("Restart")
                        : qsTr("Check")
                    fill: updater.state === "available" ? Ui.green : Ui.cardHi
                    textColor: updater.state === "available" ? Ui.outline : Ui.text
                    onClicked: updater.state === "available" || updater.state === "error" ? updater.install()
                             : updater.state === "restart" ? updater.restart() : updater.check()
                }
            }
        }

        Section { text: qsTr("DATA") }
        Group {
            SettingRow {
                title: qsTr("Saved locally")
                description: game.savePath
                PillButton { text: qsTr("Copy path"); fill: Ui.cardHi; onClicked: game.copyText(game.savePath) }
            }
        }
    }

    Dialog {
        id: confirmReset
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        title: qsTr("Reset XP & Sardines?")
        Material.roundedScale: theme.radius
        Label {
            // With the dialog's padding this fits a 360 dp phone. A width that
            // follows the window would loop through the dialog's height.
            width: 280
            wrapMode: Text.Wrap
            text: qsTr("Your level goes back to 1 and your sardines to 0. Habits, history and the island stay.")
        }
        standardButtons: Dialog.Cancel | Dialog.Reset
        onReset: { profile.resetProgress(); close() }
    }

    Dialog {
        id: usernameDialog
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        title: qsTr("Change Username")
        Material.roundedScale: theme.radius
        onOpened: usernameField.forceActiveFocus()
        // A Column, not a layout: the dialog sizes itself to its implicit size.
        Column {
            spacing: 6
            TextField {
                id: usernameField
                width: 280
                maximumLength: 20
                inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhPreferLowercase | Qt.ImhNoPredictiveText
                onAccepted: account.chooseUsername(text)
            }
            Label {
                width: 280
                wrapMode: Text.Wrap
                color: Ui.dim
                font.pixelSize: 12
                text: qsTr("3 to 20 letters (a–z), digits or _.")
            }
            // Inside the dialog: a message at the bottom would sit behind it.
            Label {
                width: 280
                visible: account.error !== ""
                wrapMode: Text.Wrap
                color: "#f0a35e"
                font.pixelSize: 13
                text: account.errorMessage
            }
        }
        // Saving keeps the dialog open until the server took the name, so a
        // taken name can be changed without typing it again.
        footer: DialogButtonBox {
            Button { text: qsTr("Cancel"); flat: true; DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
            Button {
                text: qsTr("Save")
                flat: true
                enabled: !account.busy
                onClicked: account.chooseUsername(usernameField.text)
            }
        }
        Connections {
            target: account
            function onUsernameSaved() { usernameDialog.close() }
        }
    }

    Dialog {
        id: confirmDeleteAccount
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        title: qsTr("Delete your account?")
        Material.roundedScale: theme.radius
        Label {
            width: 280
            wrapMode: Text.Wrap
            text: qsTr("Your username and friends are deleted for good. Your island, habits and sardines stay on this device.")
        }
        standardButtons: Dialog.Cancel | Dialog.Discard
        onDiscarded: { account.deleteAccount(); close() }
    }
}
