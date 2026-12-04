#!/usr/bin/env bash
# Construit l'archive Hello-linux-<version>.tar.gz : le binaire et les bibliothèques Qt qu'il utilise (plugins de
# plateforme Wayland/X11, modules QML, LayerShellQt), à plat, sans lien symbolique ni fichier spécial (la mise à
# jour intégrée les refuse). C'est ce que télécharge la mise à jour intégrée (2.1.x comme 3.x).
#
#   packaging/bundle.sh                     compile dans build-bundle/ puis empaquette
#   packaging/bundle.sh --build-dir build --no-build
#                                           empaquette un build existant (CI)
#   packaging/bundle.sh --out dist          dossier de sortie (build-bundle/dist par défaut)
#
# Variables : QMAKE (qmake de la Qt à embarquer, qmake6 par défaut), PATCHELF, HELLO_CMAKE_ARGS (options cmake
# ajoutées à la configuration), BUNDLE_LIBS (motif grep -E des bibliothèques à embarquer).
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")/.."
SOURCE="$PWD"

APP_ID=io.github.matthieuleconte1.Hello
BUILD_DIR=build-bundle
OUT_DIR=
BUILD=1
while (( $# )); do
    case "$1" in
        --build-dir) BUILD_DIR="$2"; shift 2 ;;
        --out) OUT_DIR="$2"; shift 2 ;;
        --no-build) BUILD=0; shift ;;
        *) echo "option inconnue : $1" >&2; exit 2 ;;
    esac
done
OUT_DIR="${OUT_DIR:-$BUILD_DIR/dist}"

VERSION=$(head -n1 VERSION)
if [[ ! "$VERSION" =~ ^[0-9]+\.[0-9]+\.[0-9]+(-[0-9A-Za-z.]+)?$ ]]; then
    echo "VERSION invalide : « $VERSION »" >&2
    exit 1
fi
NAME="Hello-linux-$VERSION"

QMAKE="${QMAKE:-$(command -v qmake6 || command -v qmake || true)}"
PATCHELF="${PATCHELF:-$(command -v patchelf || true)}"
[[ -x "$QMAKE" ]] || { echo "qmake introuvable (variable QMAKE)" >&2; exit 1; }
[[ -x "$PATCHELF" ]] || { echo "patchelf introuvable (variable PATCHELF)" >&2; exit 1; }
QT_LIBS=$("$QMAKE" -query QT_INSTALL_LIBS)
QT_PLUGINS=$("$QMAKE" -query QT_INSTALL_PLUGINS)
QT_QML=$("$QMAKE" -query QT_INSTALL_QML)
QT_PREFIX=$("$QMAKE" -query QT_INSTALL_PREFIX)
BUNDLE_LIBS="${BUNDLE_LIBS:-^lib(Qt6|icu|LayerShellQt)}"

if (( BUILD )); then
    # shellcheck disable=SC2086
    cmake -S . -B "$BUILD_DIR" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$QT_PREFIX" \
        -DHELLO_BUILD_TESTS=OFF -DHELLO_KWINDOWSYSTEM=OFF ${HELLO_CMAKE_ARGS:-}
    cmake --build "$BUILD_DIR" --target hello
fi
[[ -x "$BUILD_DIR/hello" ]] || { echo "$BUILD_DIR/hello introuvable" >&2; exit 1; }

STAGE="$OUT_DIR/stage"
ROOT="$STAGE/$NAME"
rm -rf "$STAGE"
mkdir -p "$ROOT"/{bin,lib,plugins,qml,hello,share/applications,share/icons/hicolor/scalable/apps}

# Le binaire : ses bibliothèques sont dans ../lib, ses chemins Qt dans qt.conf (pas de variable d'environnement,
# qui fuirait dans les applications lancées par Hello).
install -m 755 "$BUILD_DIR/hello" "$ROOT/bin/hello"
strip --strip-unneeded "$ROOT/bin/hello" 2>/dev/null || true
install -m 644 packaging/qt.conf "$ROOT/bin/qt.conf"

# Plugins Qt : seulement ceux de Qt (le dossier système peut contenir ceux d'autres projets, KDE…).
copy_plugin() {
    local category="$1"; shift
    local found=0 name
    for name in "$@"; do
        for file in "$QT_PLUGINS/$category"/$name; do
            [[ -f "$file" ]] || continue
            mkdir -p "$ROOT/plugins/$category"
            cp -L "$file" "$ROOT/plugins/$category/"
            found=1
        done
    done
    (( found )) || echo "  (aucun plugin $category/$* dans $QT_PLUGINS)"
}
copy_plugin platforms 'libqwayland*.so' libqxcb.so libqoffscreen.so
copy_plugin wayland-shell-integration libxdg-shell.so liblayer-shell.so
copy_plugin wayland-decoration-client libbradient.so libadwaita.so
copy_plugin wayland-graphics-integration-client '*.so'
copy_plugin xcbglintegrations '*.so'
copy_plugin platforminputcontexts libcomposeplatforminputcontextplugin.so libibusplatforminputcontextplugin.so
copy_plugin platformthemes libqxdgdesktopportal.so
copy_plugin imageformats libqsvg.so libqgif.so libqico.so libqjpeg.so libqwebp.so
copy_plugin iconengines libqsvgicon.so
copy_plugin tls libqopensslbackend.so libqcertonlybackend.so
[[ -n "$(find "$ROOT/plugins/platforms" -name 'libqwayland*.so' 2>/dev/null)" ]] \
    || { echo "plugin de plateforme Wayland absent de $QT_PLUGINS" >&2; exit 1; }

# Modules QML importés par l'interface (QtQuick, QtQuick.Effects, QtQuick.Layouts, QtQuick.Window) et QtQml.
cp -rL "$QT_QML/QtQml" "$ROOT/qml/"
mkdir -p "$ROOT/qml/QtQuick"
find "$QT_QML/QtQuick" -maxdepth 1 -type f -exec cp -L {} "$ROOT/qml/QtQuick/" \;
for module in Effects Layouts Window; do
    [[ -d "$QT_QML/QtQuick/$module" ]] && cp -rL "$QT_QML/QtQuick/$module" "$ROOT/qml/QtQuick/"
done
find "$ROOT/qml" \( -name '*.debug' -o -name '*.qmlc' \) -delete

# Bibliothèques : fermeture des dépendances (ldd) restreinte à Qt, ICU et LayerShellQt ; le reste (glibc,
# libwayland, libxkbcommon, fontconfig, OpenGL…) vient du système.
elf_files() {
    find "$ROOT/bin" "$ROOT/lib" "$ROOT/plugins" "$ROOT/qml" -type f \( -name '*.so' -o -name '*.so.*' -o -path '*/bin/hello' \)
}
while :; do
    added=0
    while read -r soname path; do
        [[ -e "$ROOT/lib/$soname" ]] && continue
        cp -L "$path" "$ROOT/lib/$soname"
        added=1
    done < <(elf_files | xargs -r ldd 2>/dev/null \
        | awk '$2 == "=>" && $3 ~ /^\// { print $1, $3 }' | grep -E "$BUNDLE_LIBS" | sort -u)
    (( added )) || break
done
if ! ls "$ROOT/lib" | grep -q '^libQt6Core\.so'; then
    echo "libQt6Core introuvable par ldd : la Qt de $QT_LIBS n'est pas celle du binaire ?" >&2
    exit 1
fi

# Chemins de recherche relatifs à chaque fichier : lib/ trouve ses voisines, plugins/ et qml/ remontent à lib/.
while read -r file; do
    rel="${file#"$ROOT"/}"
    depth=$(( $(tr -cd / <<<"$rel" | wc -c) ))
    up=""
    for (( i = 0; i < depth; i++ )); do up+="/.."; done
    "$PATCHELF" --set-rpath "\$ORIGIN${up}/lib" "$file" 2>/dev/null || true
done < <(elf_files | grep -v "^$ROOT/lib/")
for file in "$ROOT"/lib/*; do
    "$PATCHELF" --set-rpath '$ORIGIN' "$file" 2>/dev/null || true
done

# Intégration au bureau, installeur, et le hello/__init__.py que l'updater de la 2.1.x exige.
install -m 644 "data/$APP_ID.desktop" "$ROOT/share/applications/$APP_ID.desktop"
install -m 644 "data/$APP_ID.svg" "$ROOT/share/icons/hicolor/scalable/apps/$APP_ID.svg"
install -m 755 install.sh "$ROOT/install.sh"
install -m 644 VERSION "$ROOT/VERSION"
sed "s|@VERSION@|$VERSION|" packaging/init_stub.py > "$ROOT/hello/__init__.py"
[[ -f README.md ]] && install -m 644 README.md "$ROOT/README.md"

# Rien d'autre que des fichiers réguliers et des dossiers (updater C++ : stage refuse le reste).
odd=$(find "$ROOT" ! -type f ! -type d)
if [[ -n "$odd" ]]; then
    echo "éléments refusés par la mise à jour intégrée :" >&2
    echo "$odd" >&2
    exit 1
fi
find "$ROOT" -type d -exec chmod 755 {} +
find "$ROOT" -type f -exec chmod 644 {} +
chmod 755 "$ROOT/bin/hello" "$ROOT/install.sh"

mkdir -p "$OUT_DIR"
tar --owner=0 --group=0 --numeric-owner --sort=name -czf "$OUT_DIR/$NAME.tar.gz" -C "$STAGE" "$NAME"
echo "✓ $OUT_DIR/$NAME.tar.gz ($(du -h "$OUT_DIR/$NAME.tar.gz" | cut -f1))"
