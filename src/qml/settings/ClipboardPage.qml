pragma ComponentBehavior: Bound
import QtQuick
import Hello
import Hello.Core

// Section Presse-papiers : historique, images, limite, rétention et collage.
Column {
    id: page

    width: parent ? parent.width : Theme.panelWidth
    spacing: Theme.padding

    SettingsGroup {
        title: "Historique"

        SettingsSwitchRow {
            showSeparator: false
            settingKey: "clipboardEnabled"
            title: "Garder l'historique du presse-papiers"
            subtitle: "Les copies des gestionnaires de mots de passe sont ignorées"
            iconName: "hello-clipboard-symbolic"
        }

        SettingsSwitchRow {
            settingKey: "clipboardImages"
            title: "Garder aussi les images"
            iconName: "hello-image-symbolic"
        }

        SettingsSpinRow {
            settingKey: "clipboardLimit"
            title: "Nombre d'éléments gardés"
            minimum: 20
            maximum: 2000
            stepSize: 10
        }

        SettingsSpinRow {
            settingKey: "clipboardRetentionDays"
            title: "Durée de conservation"
            subtitle: "En jours ; 0 : sans limite"
            minimum: 0
            maximum: 365
            stepSize: 1
        }
    }

    SettingsGroup {
        title: "Coller"

        SettingsSwitchRow {
            showSeparator: false
            settingKey: "pasteOnEnter"
            title: "↵ colle dans l'app active"
            subtitle: "Avec ydotool ; sinon, Hello copie et tu colles toi-même"
        }
    }

    SettingsGroup {
        SettingsButtonRow {
            title: SettingsHost.clipboardCount > 0
                ? `Vider l'historique (${SettingsHost.clipboardCount})`
                : "Vider l'historique"
            destructive: true
            onClicked: SettingsHost.clearClipboard()
        }
    }
}
