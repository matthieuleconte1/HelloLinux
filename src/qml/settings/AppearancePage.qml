pragma ComponentBehavior: Bound
import QtQuick
import Hello
import Hello.Core

// Section Apparence : géométrie du panneau, animations et contenu des lignes.
Column {
    id: page

    width: parent ? parent.width : Theme.panelWidth
    spacing: Theme.padding

    SettingsGroup {
        title: "Panneau"

        SettingsComboRow {
            showSeparator: false
            settingKey: "panelSize"
            title: "Taille"
            options: SettingsHost.panelSizeChoices
        }

        SettingsComboRow {
            settingKey: "panelPosition"
            title: "Position"
            options: SettingsHost.panelPositionChoices
        }

        SettingsComboRow {
            settingKey: "rowDensity"
            title: "Densité des lignes"
            iconName: "hello-density-symbolic"
            options: SettingsHost.rowDensityChoices
        }

        SettingsSliderRow {
            settingKey: "textScale"
            title: "Taille du texte"
            iconName: "hello-text-size-symbolic"
            minimum: 0.85
            maximum: 1.3
            decimals: 2
            marks: [
                { value: 0.85, label: "Petit" },
                { value: 1.0, label: "Normal" },
                { value: 1.3, label: "Grand" }
            ]
        }

        SettingsSliderRow {
            settingKey: "cornerRadius"
            title: "Arrondi des coins"
            minimum: 12
            maximum: 32
            decimals: 0
            unitSuffix: "px"
            marks: [
                { value: 12, label: "Carré" },
                { value: 32, label: "Rond" }
            ]
        }
    }

    SettingsGroup {
        title: "Animations"
        actionLabel: "Essayer"
        onActionClicked: SettingsHost.previewLauncher()

        SettingsSwitchRow {
            id: animSwitch
            showSeparator: false
            settingKey: "animations"
            title: "Animer Hello"
            subtitle: "Coupé aussi quand le bureau demande moins d'animations"
            iconName: "hello-motion-symbolic"
        }

        SettingsComboRow {
            settingKey: "motionIntensity"
            title: "Amplitude"
            subtitle: "Distance des mouvements et force des rebonds"
            options: SettingsHost.motionIntensityChoices
            enabled: animSwitch.checked
        }

        SettingsSliderRow {
            settingKey: "animationSpeed"
            title: "Vitesse"
            iconName: "hello-speed-symbolic"
            minimum: 0.5
            maximum: 2.0
            decimals: 2
            marks: [
                { value: 0.5, label: "Lente" },
                { value: 1.0, label: "Normale" },
                { value: 2.0, label: "Rapide" }
            ]
            enabled: animSwitch.checked
        }

        SettingsSwitchRow {
            settingKey: "launchEffects"
            title: "Fondu en ouvrant une app"
            enabled: animSwitch.checked
        }

        SettingsSwitchRow {
            settingKey: "asciiDecode"
            title: "Décodage ASCII"
            subtitle: "Textes et icônes, aussi en tapant et à chaque sélection"
            enabled: animSwitch.checked
        }
    }

    SettingsGroup {
        title: "Contenu des lignes"

        SettingsSwitchRow {
            showSeparator: false
            settingKey: "showSubtitles"
            title: "Sous-titres"
            subtitle: "La description sous chaque titre"
        }

        SettingsSwitchRow {
            settingKey: "showAccessories"
            title: "Étiquettes à droite"
            subtitle: "Ouverte, Dossier, branche git…"
        }

        SettingsSwitchRow {
            settingKey: "showHints"
            title: "Touches dans le pied de page"
            subtitle: "↵ Ouvrir, Ctrl ↵…"
        }

        SettingsSwitchRow {
            settingKey: "focusMode"
            title: "Mode focus"
            subtitle: "À l'ouverture, seulement la barre de recherche"
            iconName: "hello-focus-symbolic"
        }
    }

    SettingsGroup {
        SettingsButtonRow {
            title: "Rétablir l'apparence d'origine"
            onClicked: SettingsHost.resetAppearance()
        }
    }
}
