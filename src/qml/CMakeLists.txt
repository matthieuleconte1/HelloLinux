# Module QML « Hello » : un fichier QML ajouté ici est chargé par l'exécutable (plugin statique).
qt_policy(SET QTP0004 NEW)
qt_add_library(hello_qml STATIC)
set_source_files_properties(Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(hello_qml
  URI Hello
  VERSION 1.0
  RESOURCE_PREFIX /qt/qml
  QML_FILES
    Main.qml
    Panel.qml
    SearchField.qml
    SmoothCursor.qml
    KindBadge.qml
    RowIcon.qml
    ResultList.qml
    ResultRow.qml
    AppTile.qml
    RecentTiles.qml
    features/AppGrid.qml
    Footer.qml
    Keycap.qml
    ActionsMenu.qml
    Theme.qml
    Arrival.qml
    Glide.qml
    style/default/Selection.qml
    style/default/Background.qml
    text/MarkdownView.qml
    features/OutputView.qml
    features/StatsView.qml
    features/ClipboardView.qml
    features/EmojiGrid.qml
    features/ColorView.qml
    agent/AgentView.qml
    agent/Attachment.qml
    settings/SettingsWindow.qml
    settings/SettingsGroup.qml
    settings/SettingsSwitchRow.qml
    settings/SettingsComboRow.qml
    settings/SettingsSliderRow.qml
    settings/SettingsSpinRow.qml
    settings/SettingsEntryRow.qml
    settings/SettingsStatusRow.qml
    settings/SettingsButtonRow.qml
    settings/GeneralPage.qml
    settings/AppearancePage.qml
    settings/SearchPage.qml
    settings/ClipboardPage.qml
    settings/AgentPage.qml
)
