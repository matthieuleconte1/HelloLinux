#!/usr/bin/env bash
# ./install.sh            → installe Hello pour l'utilisateur (~/.local) et le lance
# ./install.sh dist       → build-bundle/dist/Hello-linux-<version>.tar.gz (ce que la mise à jour intégrée télécharge)
# ./install.sh --update   → utilisé par la mise à jour intégrée : installe et relance Hello en arrière-plan
# ./install.sh uninstall  → retire Hello (les réglages et l'historique restent dans ~/.config/hello et ~/.local/share/hello)
#
# Lancé depuis les sources, il construit d'abord l'archive (packaging/bundle.sh, Qt du système) puis installe
# celle-ci. Lancé depuis l'archive (mise à jour intégrée de la 2.1.x ou de la 3.x comprise), il installe le
# dossier dans ~/.local/share/hello/app/<version> et y fait pointer ~/.local/bin/hello.
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")"

# Lancé par la mise à jour intégrée de la 2.1, install.sh hérite de ce que son bin/hello ajoute à l'environnement
# (gtk4-layer-shell préchargée, son dossier dans PYTHONPATH) : la 3.x relancée ne doit pas les recevoir. Même règle
# que src/search/launch_env.cpp ; les valeurs propres à l'utilisateur sont gardées.
clean_inherited_env() {
    local parts=() kept=() part
    if [[ -n "${LD_PRELOAD+x}" ]]; then
        IFS=': ' read -ra parts <<<"$LD_PRELOAD"
        for part in "${parts[@]}"; do
            [[ -n "$part" && ! "$part" =~ (^|/)libgtk4-layer-shell\.so(\.[0-9]+)*$ ]] && kept+=("$part")
        done
        if (( ${#kept[@]} )); then LD_PRELOAD=$(IFS=:; echo "${kept[*]}"); export LD_PRELOAD; else unset LD_PRELOAD; fi
    fi
    kept=()
    if [[ -n "${PYTHONPATH+x}" ]]; then
        IFS=: read -ra parts <<<"$PYTHONPATH"
        for part in "${parts[@]}"; do
            [[ -z "$part" || ( -f "$part/hello/__init__.py" && -f "$part/bin/hello" ) ]] || kept+=("$part")
        done
        if (( ${#kept[@]} )); then PYTHONPATH=$(IFS=:; echo "${kept[*]}"); export PYTHONPATH; else unset PYTHONPATH; fi
    fi
}
clean_inherited_env

APP_ID=io.github.matthieuleconte1.Hello
DATA_HOME="${XDG_DATA_HOME:-$HOME/.local/share}"
BIN_DIR="$HOME/.local/bin"
APP_ROOT="$DATA_HOME/hello/app"
APPS_DIR="$DATA_HOME/applications"
ICON_DIR="$DATA_HOME/icons/hicolor/scalable/apps"
AUTOSTART="${XDG_CONFIG_HOME:-$HOME/.config}/autostart/$APP_ID.desktop"
MODE="${1:-}"

if [[ "$MODE" == "dist" ]]; then
    exec packaging/bundle.sh "${@:2}"
fi

# Sans bin/qt.conf ni lib/, on est dans les sources : on construit l'archive, puis on installe celle-ci.
if [[ "$MODE" != "uninstall" && ! ( -f bin/qt.conf && -d lib ) ]]; then
    packaging/bundle.sh
    exec "build-bundle/dist/stage/Hello-linux-$(head -n1 VERSION)/install.sh" "$@"
fi

is_python_launcher() {
    [[ -f "$1" ]] && grep -qs 'python3 -m hello' "$1"
}

# PID du programme qui tient le nom D-Bus de Hello sur le bus de session (2.1 comme 3.x), vide sinon.
bus_owner_pid() {
    local out
    if command -v gdbus >/dev/null; then
        out=$(gdbus call --session --dest org.freedesktop.DBus --object-path /org/freedesktop/DBus \
            --method org.freedesktop.DBus.GetConnectionUnixProcessID "$APP_ID" 2>/dev/null) || return 0
    elif command -v busctl >/dev/null; then
        out=$(busctl --user call org.freedesktop.DBus /org/freedesktop/DBus org.freedesktop.DBus \
            GetConnectionUnixProcessID s "$APP_ID" 2>/dev/null) || return 0
    else
        return 1
    fi
    grep -oE '[0-9]+' <<<"${out#*uint32}" | head -n1
}

wait_gone() {
    local pid="$1" i
    for (( i = 0; i < 50; i++ )); do
        kill -0 "$pid" 2>/dev/null || return 0
        sleep 0.1
    done
    return 1
}

# Attend jusqu'à 3 s que le nom D-Bus de Hello soit libéré ; faux s'il est encore tenu (ou invérifiable).
wait_bus_free() {
    local i pid
    for (( i = 0; i < 30; i++ )); do
        pid=$(bus_owner_pid) || return 1
        [[ -z "$pid" ]] && return 0
        sleep 0.1
    done
    return 1
}

# Arrête le Hello en cours, 2.1 (Python) ou 3.x (C++), sans compter sur le --quit du nouveau binaire.
stop_hello() {
    local current pid
    current=$(readlink -f "$BIN_DIR/hello" 2>/dev/null || true)
    if [[ -n "$current" && -x "$current" ]]; then
        if is_python_launcher "$current"; then
            # La 2.1 a sa propre commande (Gio) : elle arrête le presse-papiers, le raccourci et l'IA proprement.
            timeout 5 "$current" --quit >/dev/null 2>&1 || true
        else
            QT_QPA_PLATFORM=offscreen timeout 5 "$current" --quit >/dev/null 2>&1 || true
        fi
        # --quit revient dès l'appel envoyé : on laisse l'instance finir de s'arrêter avant tout signal.
        wait_bus_free && return 0
    fi
    if pid=$(bus_owner_pid); then
        # Encore là (2.1 figée, autre copie…) : signal au processus qui tient le nom, s'il s'agit bien de Hello.
        if [[ -n "$pid" ]] && tr '\0' ' ' < "/proc/$pid/cmdline" 2>/dev/null | grep -qE '(-m hello|/hello)( |$)'; then
            kill -TERM "$pid" 2>/dev/null || true
            wait_gone "$pid" || kill -KILL "$pid" 2>/dev/null || true
        fi
    else
        # Ni gdbus ni busctl : on cherche le processus par son nom.
        pkill -TERM -u "$(id -u)" -f '(^|/)python3(\.[0-9]+)? -m hello( |$)' 2>/dev/null || true
        sleep 0.5
    fi
}

if [[ "$MODE" == "uninstall" ]]; then
    stop_hello
    rm -f "$BIN_DIR/hello" "$APPS_DIR/$APP_ID.desktop" "$ICON_DIR/$APP_ID.svg" "$AUTOSTART"
    echo "✓ Hello retiré"
    exit 0
fi

VERSION=$(head -n1 VERSION)
# Même règle que packaging/bundle.sh : jamais de chemin vide ou bizarre sous app/ (rm -rf plus bas).
if [[ ! "$VERSION" =~ ^[0-9]+\.[0-9]+\.[0-9]+(-[0-9A-Za-z.]+)?$ ]]; then
    echo "VERSION invalide : « $VERSION »" >&2
    exit 1
fi
TARGET="$APP_ROOT/$VERSION"

# Dépendances : tout Qt est dans l'archive ; wl-clipboard et ydotool restent conseillés (Hello le redit au
# lancement). Une bibliothèque système absente est signalée sans bloquer l'installation.
missing=()
command -v wl-paste >/dev/null || missing+=(wl-clipboard)
if (( ${#missing[@]} )); then
    echo "Il manque : ${missing[*]}"
    if command -v pacman >/dev/null; then
        echo "  sudo pacman -S --needed wl-clipboard"
    elif command -v apt >/dev/null; then
        echo "  sudo apt install wl-clipboard"
    elif command -v dnf >/dev/null; then
        echo "  sudo dnf install wl-clipboard"
    fi
    echo "(Hello marche sans, avec moins de fonctions.)"
fi
if command -v ldd >/dev/null; then
    libs=$(ldd bin/hello lib/*.so* plugins/platforms/*.so 2>/dev/null | awk '/not found/ { print $1 }' | sort -u | tr '\n' ' ')
    [[ -n "$libs" ]] && echo "  Bibliothèques système introuvables : $libs"
fi

stop_hello

# Le dossier de la version : la mise à jour intégrée l'a déjà décompressé là ; sinon on y copie l'archive.
mkdir -p "$APP_ROOT"
chmod 700 "$APP_ROOT"
# Restes d'une installation interrompue.
find "$APP_ROOT" -mindepth 1 -maxdepth 1 -type d \( -name '.install-*' -o -name '.replaced-*' \) \
    -exec rm -rf {} + 2>/dev/null || true
if [[ "$(readlink -f "$PWD")" != "$(readlink -f "$TARGET" 2>/dev/null || echo "$TARGET")" ]]; then
    # Copie complète à côté, puis renommages : app/<version> est toujours soit l'ancien dossier, soit le nouveau.
    staging=$(mktemp -d "$APP_ROOT/.install-XXXXXX")
    cp -R "$PWD/." "$staging/"
    chmod 755 "$staging"
    if [[ -e "$TARGET" ]]; then
        replaced=$(mktemp -u "$APP_ROOT/.replaced-XXXXXX")
        mv -T "$TARGET" "$replaced"
        mv -T "$staging" "$TARGET"
        rm -rf "$replaced" || true
    else
        mv -T "$staging" "$TARGET"
    fi
fi
cd "$TARGET"

mkdir -p "$BIN_DIR" "$APPS_DIR" "$ICON_DIR"
ln -sfn "$TARGET/bin/hello" "$BIN_DIR/hello"
sed "s|@EXEC@|$BIN_DIR/hello|" "share/applications/$APP_ID.desktop" > "$APPS_DIR/$APP_ID.desktop"
cp "share/icons/hicolor/scalable/apps/$APP_ID.svg" "$ICON_DIR/$APP_ID.svg"
# Lancement à l'ouverture de session déjà activé : il suit le lanceur installé (une ancienne copie a pu bouger).
[[ -f "$AUTOSTART" ]] && sed -i "s|^Exec=.*|Exec=$BIN_DIR/hello --background|" "$AUTOSTART"
update-desktop-database "$APPS_DIR" 2>/dev/null || true
gtk-update-icon-cache -q "${ICON_DIR%/scalable/apps}" 2>/dev/null || true
echo "✓ installé : $BIN_DIR/hello ($VERSION)"

case ":$PATH:" in *":$BIN_DIR:"*) ;; *) echo "  (ajoute $BIN_DIR à ton PATH pour taper « hello »)";; esac

if ! command -v ydotool >/dev/null; then
    echo "  Collage direct (↵ colle dans l'app active) : installe ydotool, puis « systemctl --user enable --now ydotool »"
fi

if [[ "$MODE" == "--update" ]]; then
    # Mise à jour intégrée : Hello revient sans ouvrir le panneau, et prévient qu'il est à jour.
    setsid "$BIN_DIR/hello" --background >/dev/null 2>&1 < /dev/null &
    exit 0
fi
setsid "$BIN_DIR/hello" >/dev/null 2>&1 < /dev/null &
echo "✓ lancé — la première fois, le bureau demande de confirmer le raccourci (Alt Espace : sur Plasma, il est repris à KRunner, qui garde Alt F2)"
