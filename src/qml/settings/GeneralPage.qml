pragma ComponentBehavior: Bound
import QtQuick
import Hello
import Hello.Core

// Section Général : raccourci global, démarrage, mises à jour et diagnostic système.
Column {
    id: page

    width: parent ? parent.width : Theme.panelWidth
    spacing: Theme.padding

    SettingsGroup {
        title: "Raccourci pour ouvrir Hello"
        description: "Sans raccourci, « hello --toggle » peut être associé à une touche dans les réglages du système."

        SettingsStatusRow {
            showSeparator: false
            title: "Raccourci"
            ok: SettingsHost.hotkeyActive
            detail: SettingsHost.hotkeyStatusDetail
            actionLabel: "Changer…"
            onActionClicked: SettingsHost.configureHotkey()
        }

        SettingsComboRow {
            settingKey: "hotkey"
            title: "Combinaison"
            subtitle: "Sur Plasma, Hello la reprend à l'action qui l'utilisait"
            iconName: "hello-keyboard-symbolic"
            options: SettingsHost.hotkeyChoices
        }
    }

    SettingsGroup {
        title: "Démarrage"

        SettingsSwitchRow {
            showSeparator: false
            title: "Lancer Hello à l'ouverture de session"
            iconName: "hello-login-symbolic"
            externalChecked: SettingsHost.autostartEnabled
            onToggled: checked => SettingsHost.setAutostartEnabled(checked)
        }

        SettingsSwitchRow {
            settingKey: "showTrayIcon"
            title: "Icône dans la zone de notification"
            subtitle: "Clic : ouvrir Hello · clic droit : le menu"
            iconName: "hello-apps-symbolic"
        }
    }

    SettingsGroup {
        title: "Mises à jour"
        description: `Depuis les releases GitHub de ${SettingsHost.repo}. Hello vérifie l'archive avant de l'installer.`

        SettingsStatusRow {
            showSeparator: false
            title: `Hello ${SettingsHost.version}`
            iconName: "hello-update-symbolic"
            iconTint: Theme.accent
            detail: SettingsHost.updateStatusText
            actionLabel: SettingsHost.updateButtonLabel
            actionEnabled: !SettingsHost.updateBusy
            actionSuggested: SettingsHost.updateHasPending
            secondaryLabel: SettingsHost.updateHasPending ? "Nouveautés" : ""
            onActionClicked: SettingsHost.triggerUpdateAction()
            onSecondaryClicked: SettingsHost.openUpdateNotes()
        }

        SettingsSwitchRow {
            settingKey: "autoUpdateCheck"
            title: "Vérifier toutes les 6 heures"
        }

        SettingsSwitchRow {
            settingKey: "autoUpdateInstall"
            title: "Installer automatiquement"
            subtitle: "Quand le panneau est fermé ; Hello se relance en arrière-plan et te prévient"
        }

        SettingsSwitchRow {
            settingKey: "updatePrereleases"
            title: "Proposer aussi les préversions (alpha, bêta)"
        }
    }

    SettingsGroup {
        title: "État du système"
        description: "Ce dont Hello a besoin sur ce bureau."

        Repeater {
            model: SettingsHost.diagnostics

            delegate: SettingsStatusRow {
                required property int index
                required property var modelData

                showSeparator: index > 0
                title: String(modelData.title)
                ok: Boolean(modelData.ok)
                detail: String(modelData.detail)
            }
        }
    }
}
