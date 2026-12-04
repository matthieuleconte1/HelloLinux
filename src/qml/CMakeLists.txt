# Module QML « Hello » : un fichier QML ajouté ici est chargé par l'exécutable (plugin statique).
qt_add_library(hello_qml STATIC)
set_source_files_properties(Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(hello_qml
  URI Hello
  VERSION 1.0
  RESOURCE_PREFIX /qt/qml
  QML_FILES
    Main.qml
    Panel.qml
    ResultList.qml
    ResultRow.qml
    Theme.qml
    features/ClipboardView.qml
    features/EmojiGrid.qml
    features/ColorView.qml
)
