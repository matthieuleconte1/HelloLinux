#!/usr/bin/env bash
# Essai local de la mise à jour 2.1.4 → 3.0, puis 3.0 → 3.0 suivante, sans GitHub ni toucher au vrai HOME.
#
#   scripts/test-migration.sh [archive.tar.gz]
#
# Sans argument, l'archive est construite par packaging/bundle.sh (Qt du système). Tout se passe dans un dossier
# temporaire : HOME et XDG_* y pointent, un bus D-Bus de session privé (dbus-run-session), pas d'affichage
# (QT_QPA_PLATFORM=offscreen, WAYLAND_DISPLAY et DISPLAY retirés). Un petit serveur HTTP local imite l'API des
# releases GitHub ; l'updater de la 2.1 y est redirigé dans le script de l'essai (urllib), celui de la 3.0 par
# HELLO_UPDATE_RELEASES_URL (acceptée seulement sur la boucle locale).
#
# 1. Une 2.1.4 « installée » (le Python du dépôt, lien ~/.local/bin/hello, lancement à l'ouverture de session) et
#    une fausse instance 2.1 qui tient le nom D-Bus de Hello ; données 2.1 (frécence, presse-papiers, conversations).
# 2. L'updater de la 2.1 (hello/updater.py) trouve la 3.0 en préversion, la télécharge, stage() l'accepte
#    (__version__), install.sh --update arrête la 2.1, installe la 3.0 et la relance en arrière-plan. L'updater
#    tourne avec l'environnement que pose le bin/hello de la 2.1 (gtk4-layer-shell dans LD_PRELOAD, son dossier
#    dans PYTHONPATH) : la 3.0 relancée ne doit pas en hériter.
# 3. La 3.0 relancée trouve une version suivante (même archive renumérotée), son updater C++ l'installe.
# Les données 2.1 doivent sortir intactes de chaque étape.
set -euo pipefail

APP_ID=io.github.matthieuleconte1.Hello

fail() { echo "✗ $*" >&2; exit 1; }
ok() { echo "✓ $*"; }

# Attend qu'une condition (commande) devienne vraie, au plus $1 secondes.
wait_for() {
    local seconds="$1"; shift
    local i
    for (( i = 0; i < seconds * 10; i++ )); do
        "$@" && return 0
        sleep 0.1
    done
    return 1
}

if [[ "${1:-}" != "--inner" ]]; then
    REPO="$(cd "$(dirname "$(readlink -f "$0")")/.." && pwd)"
    for tool in dbus-run-session gdbus python3 tar curl; do
        command -v "$tool" >/dev/null || fail "$tool est nécessaire"
    done
    REAL_HOME="$HOME"
    REAL_CONFIG="${XDG_CONFIG_HOME:-$HOME/.config}"
    REAL_DATA="${XDG_DATA_HOME:-$HOME/.local/share}"
    WORK=$(mktemp -d "${TMPDIR:-/tmp}/hello-migration-XXXXXX")
    SERVER_PID=
    cleanup() {
        [[ -n "$SERVER_PID" ]] && kill "$SERVER_PID" 2>/dev/null
        # Ce qui a pu survivre au bus privé : uniquement les processus lancés depuis le dossier de l'essai.
        pkill -f "$WORK/" 2>/dev/null || true
        if [[ -z "${KEEP:-}" ]]; then rm -rf "$WORK"; else echo "(dossier gardé : $WORK)"; fi
    }
    trap cleanup EXIT

    # Empreinte du vrai HOME avant l'essai : il ne doit pas bouger.
    real_state() {
        ls -la --time-style=full-iso "$REAL_HOME/.local/bin/hello" "$REAL_DATA/hello/app" \
            "$REAL_DATA/applications/$APP_ID.desktop" "$REAL_CONFIG/autostart/$APP_ID.desktop" 2>/dev/null || true
    }
    BEFORE=$(real_state)

    ARCHIVE="${1:-}"
    if [[ -z "$ARCHIVE" ]]; then
        "$REPO/packaging/bundle.sh" >/dev/null
        ARCHIVE="$REPO/build-bundle/dist/Hello-linux-$(head -n1 "$REPO/VERSION").tar.gz"
    fi
    [[ -f "$ARCHIVE" ]] || fail "archive introuvable : $ARCHIVE"
    ARCHIVE=$(readlink -f "$ARCHIVE")
    VERSION=$(basename "$ARCHIVE" .tar.gz); VERSION=${VERSION#Hello-linux-}
    NEXT="$VERSION.99"

    # Archive suivante : la même, renumérotée (VERSION et hello/__init__.py ; le binaire reste le même).
    mkdir -p "$WORK/www" "$WORK/repack"
    cp "$ARCHIVE" "$WORK/www/"
    tar -xzf "$ARCHIVE" -C "$WORK/repack"
    mv "$WORK/repack/Hello-linux-$VERSION" "$WORK/repack/Hello-linux-$NEXT"
    echo "$NEXT" > "$WORK/repack/Hello-linux-$NEXT/VERSION"
    sed -i "s|^__version__ = .*|__version__ = \"$NEXT\"|" "$WORK/repack/Hello-linux-$NEXT/hello/__init__.py"
    tar --owner=0 --group=0 -czf "$WORK/www/Hello-linux-$NEXT.tar.gz" -C "$WORK/repack" "Hello-linux-$NEXT"
    rm -rf "$WORK/repack"

    PORT=$(python3 -c 'import socket; s = socket.socket(); s.bind(("127.0.0.1", 0)); print(s.getsockname()[1])')
    python3 -m http.server "$PORT" --bind 127.0.0.1 --directory "$WORK/www" >"$WORK/http.log" 2>&1 &
    SERVER_PID=$!
    wait_for 10 curl -sf -o /dev/null "http://127.0.0.1:$PORT/" || fail "serveur HTTP local muet"

    export HOME="$WORK/home"
    export XDG_CONFIG_HOME="$HOME/.config" XDG_DATA_HOME="$HOME/.local/share" XDG_CACHE_HOME="$HOME/.cache"
    export XDG_STATE_HOME="$HOME/.local/state" XDG_RUNTIME_DIR="$WORK/run"
    export QT_QPA_PLATFORM=offscreen
    export HELLO_UPDATE_RELEASES_URL="http://127.0.0.1:$PORT/releases.json"
    unset WAYLAND_DISPLAY DISPLAY DBUS_SESSION_BUS_ADDRESS XDG_CONFIG_DIRS
    # Le vrai ~/.local/bin ne doit pas servir.
    PATH=$(tr ':' '\n' <<<"$PATH" | grep -vxF "$REAL_HOME/.local/bin" | paste -sd:)
    export PATH REPO WORK VERSION NEXT PORT
    mkdir -p "$HOME" "$XDG_RUNTIME_DIR"
    chmod 700 "$XDG_RUNTIME_DIR"
    [[ "$(readlink -f "$HOME")" != "$(readlink -f "$REAL_HOME")" ]] || fail "HOME n'est pas isolé"

    status=0
    dbus-run-session -- bash "$0" --inner || status=$?
    if [[ "$(real_state)" != "$BEFORE" ]]; then
        echo "✗ le vrai HOME a changé :" >&2
        diff <(echo "$BEFORE") <(real_state) >&2 || true
        status=1
    fi
    (( status == 0 )) && ok "vrai HOME intact" && echo "Migration locale : tout est passé."
    exit "$status"
fi

# ─── Dans le bus privé ────────────────────────────────────────────────────────────────────────────────────────
WWW="$WORK/www"
BIN_DIR="$HOME/.local/bin"
APP_ROOT="$XDG_DATA_HOME/hello/app"
AUTOSTART="$XDG_CONFIG_HOME/autostart/$APP_ID.desktop"
OLD="$APP_ROOT/2.1.4"

publish() {
    # Releases façon GitHub, la plus récente d'abord, en préversion.
    python3 - "$WWW/releases.json" "$PORT" "$@" <<'PY'
import json, sys
path, port, versions = sys.argv[1], sys.argv[2], sys.argv[3:]
base = f"http://127.0.0.1:{port}"
json.dump([{"tag_name": f"v{v}", "html_url": f"{base}/v{v}", "body": "Essai local", "draft": False,
            "prerelease": True,
            "assets": [{"name": f"Hello-linux-{v}.tar.gz", "browser_download_url": f"{base}/Hello-linux-{v}.tar.gz"}]}
           for v in versions], open(path, "w"))
PY
}

bus_owner_pid() {
    gdbus call --session --dest org.freedesktop.DBus --object-path /org/freedesktop/DBus \
        --method org.freedesktop.DBus.GetConnectionUnixProcessID "$APP_ID" 2>/dev/null | grep -oE '[0-9]+' | tail -n1
}
owner_exe_in() {
    local pid
    pid=$(bus_owner_pid) || return 1
    [[ -n "$pid" && "$(readlink -f "/proc/$pid/exe")" == "$1"/* ]]
}
link_points_to() { [[ "$(readlink -f "$BIN_DIR/hello")" == "$1" ]]; }
missing() { [[ ! -e "$1" ]]; }

data_sums() {
    (cd "$XDG_DATA_HOME/hello" && sha256sum usage.json clipboard.json chats.json clipboard/*)
}

# ── 1. Une 2.1.4 installée, en cours d'exécution, avec ses données ──
mkdir -p "$OLD" "$BIN_DIR" "$XDG_DATA_HOME/applications" "$(dirname "$AUTOSTART")" "$XDG_DATA_HOME/hello/clipboard" \
    "$XDG_CONFIG_HOME/hello"
cp -R "$REPO/hello" "$REPO/bin" "$REPO/data" "$OLD/"
find "$OLD" -name __pycache__ -prune -exec rm -rf {} +
grep -q '^__version__ = "2.1.4"$' "$OLD/hello/__init__.py" || fail "le dépôt ne contient pas la 2.1.4"
ln -s "$OLD/bin/hello" "$BIN_DIR/hello"
sed "s|@EXEC@|$BIN_DIR/hello|" "$OLD/data/$APP_ID.desktop" > "$XDG_DATA_HOME/applications/$APP_ID.desktop"
printf '[Desktop Entry]\nType=Application\nName=Hello\nExec=%s --background\nX-GNOME-Autostart-enabled=true\n' \
    "$OLD/bin/hello" > "$AUTOSTART"
cat > "$XDG_CONFIG_HOME/hello/settings.json" <<'JSON'
{
 "autoUpdateCheck": true,
 "autoUpdateInstall": true,
 "updatePrereleases": true,
 "cleCinqInconnue": "gardée"
}
JSON
cat > "$XDG_DATA_HOME/hello/usage.json" <<'JSON'
{
 "app:org.example.Editeur.desktop": {
  "count": 12,
  "first": 1764000000.0,
  "last": 1764100000.0,
  "recent": [1764090000.0, 1764100000.0],
  "queries": {"e": 3, "ed": 2}
 }
}
JSON
cat > "$XDG_DATA_HOME/hello/clipboard.json" <<'JSON'
[
 {
  "id": "11111111-1111-4111-8111-111111111111",
  "kind": "text",
  "text": "Bonjour à toi",
  "date": 1764000500.25,
  "pinned": true
 }
]
JSON
printf 'image factice' > "$XDG_DATA_HOME/hello/clipboard/exemple.png"
cat > "$XDG_DATA_HOME/hello/chats.json" <<'JSON'
[
 {
  "id": "aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaaa",
  "turns": [
   {
    "id": "bbbbbbbb-bbbb-4bbb-8bbb-bbbbbbbbbbbb",
    "date": 1764000600.0,
    "level": 1,
    "request": "Quelle heure est-il ?",
    "answer": "Midi.",
    "kind": "answer",
    "steps": [],
    "attachments": [],
    "sessionID": null,
    "engine": "hermes"
   }
  ]
 }
]
JSON
SUMS=$(data_sums)

# Fausse 2.1 en cours : un « python3 -m hello » qui tient le nom D-Bus de Hello (la vraie a besoin d'un écran).
mkdir -p "$WORK/fake21/hello"
cat > "$WORK/fake21/hello/__main__.py" <<'PY'
from gi.repository import Gio, GLib
loop = GLib.MainLoop()
Gio.bus_own_name(Gio.BusType.SESSION, "io.github.matthieuleconte1.Hello", Gio.BusNameOwnerFlags.NONE,
                 None, None, lambda *a: loop.quit())
loop.run()
PY
touch "$WORK/fake21/hello/__init__.py"
(cd "$WORK/fake21" && exec python3 -m hello --background) &
FAKE_PID=$!
wait_for 10 bash -c "[[ \"\$(gdbus call --session --dest org.freedesktop.DBus --object-path /org/freedesktop/DBus \
    --method org.freedesktop.DBus.GetConnectionUnixProcessID $APP_ID 2>/dev/null)\" == *$FAKE_PID* ]]" \
    || fail "la fausse 2.1 n'a pas pris le nom D-Bus"
ok "2.1.4 installée et en cours (pid $FAKE_PID)"

# ── 2. L'updater de la 2.1 installe la 3.0 ──
publish "$VERSION"
# L'environnement que pose le bin/hello de la 2.1 (bin/hello : même liste de chemins), plus un PYTHONPATH propre
# à l'utilisateur, qui doit survivre.
LAYER_SHELL="$WORK/absente/libgtk4-layer-shell.so"
for lib in /usr/lib/libgtk4-layer-shell.so /usr/lib64/libgtk4-layer-shell.so \
           /usr/lib/x86_64-linux-gnu/libgtk4-layer-shell.so /usr/lib/aarch64-linux-gnu/libgtk4-layer-shell.so \
           /usr/lib/libgtk4-layer-shell.so.0 /usr/lib/x86_64-linux-gnu/libgtk4-layer-shell.so.0; do
    if [[ -e "$lib" ]]; then LAYER_SHELL="$lib"; break; fi
done
USER_PY="$WORK/userpy"
mkdir -p "$USER_PY"
LD_PRELOAD="$LAYER_SHELL${LD_PRELOAD:+:$LD_PRELOAD}" PYTHONPATH="$OLD:$USER_PY${PYTHONPATH:+:$PYTHONPATH}" \
    timeout 120 python3 - "$VERSION" <<'PY' || fail "l'updater de la 2.1 a échoué"
import os, sys
import urllib.request
import gi
from gi.repository import GLib
from hello import updater
from hello.updater import Updater

# La 2.1.4 interroge l'API GitHub : l'essai la redirige vers le serveur local, sans toucher à hello/updater.py.
_request = urllib.request.Request


def local_request(url, *args, **kwargs):
    if url.startswith("https://api.github.com/"):
        url = os.environ["HELLO_UPDATE_RELEASES_URL"]
    return _request(url, *args, **kwargs)


urllib.request.Request = local_request

version = sys.argv[1]
loop = GLib.MainLoop()
seen = []

def changed():
    seen.append(Updater.state)
    if Updater.state == "failed":
        print(f"échec : {Updater.error}", file=sys.stderr)
        loop.quit()

def poll():
    # swap() écrit updated.json juste avant de lancer install.sh --update.
    if os.path.exists(updater.MARKER):
        loop.quit()
        return False
    return True

Updater.on_change = changed
Updater.check()
GLib.timeout_add(100, poll)
GLib.timeout_add_seconds(100, loop.quit)
loop.run()
if Updater.state == "failed" or not Updater.pending or Updater.pending["version"] != version:
    sys.exit(f"états : {seen}, en attente : {Updater.pending}")
print(f"  updater 2.1 : {' → '.join(seen)}")
PY
NEW="$APP_ROOT/$VERSION"
grep -q "^__version__ = \"$VERSION\"$" "$NEW/hello/__init__.py" || fail "stage 2.1 : __version__ absent"
ok "la 2.1 accepte l'archive (stage, __version__ = $VERSION)"

wait_for 60 link_points_to "$NEW/bin/hello" || fail "install.sh --update n'a pas changé le lien"
wait_for 10 bash -c "! kill -0 $FAKE_PID 2>/dev/null" || fail "install.sh n'a pas arrêté la 2.1"
wait $FAKE_PID 2>/dev/null || true
ok "install.sh --update arrête la 2.1 et pointe ~/.local/bin/hello vers $NEW"

# install.sh relance la 3.0 en dernier : une fois qu'elle tient le nom, .desktop, icône et autostart sont posés.
wait_for 30 owner_exe_in "$NEW" || fail "la 3.0 ne s'est pas relancée"
grep -qx "Exec=$BIN_DIR/hello" "$XDG_DATA_HOME/applications/$APP_ID.desktop" || fail ".desktop"
[[ -f "$XDG_DATA_HOME/icons/hicolor/scalable/apps/$APP_ID.svg" ]] || fail "icône"
grep -qx "Exec=$BIN_DIR/hello --background" "$AUTOSTART" || fail "lancement à l'ouverture de session non suivi"
ok ".desktop, icône et lancement à l'ouverture de session suivis"

wait_for 15 missing "$XDG_DATA_HOME/hello/updated.json" || fail "la 3.0 n'a pas lu updated.json"
ok "la 3.0 tourne (pid $(bus_owner_pid)) et a pris le relais de la mise à jour"
NEW_ENV=$(tr '\0' '\n' < "/proc/$(bus_owner_pid)/environ")
! grep -qE '^LD_PRELOAD=(.*[: ])?[^: ]*libgtk4-layer-shell' <<<"$NEW_ENV" || fail "la 3.0 a hérité de gtk4-layer-shell"
! grep -qE "^PYTHONPATH=(.*:)?$OLD(:|\$)" <<<"$NEW_ENV" || fail "la 3.0 a hérité du PYTHONPATH de la 2.1"
grep -qE "^PYTHONPATH=$USER_PY(:|\$)" <<<"$NEW_ENV" || fail "le PYTHONPATH de l'utilisateur a été perdu"
ok "la 3.0 relancée n'a ni gtk4-layer-shell ni le dossier de la 2.1 dans son environnement"
[[ "$(data_sums)" == "$SUMS" ]] || fail "données 2.1 modifiées par la mise à jour"
ok "frécence, presse-papiers et conversations intacts"

# ── 3. L'updater C++ installe la version suivante ──
publish "$NEXT" "$VERSION"
"$BIN_DIR/hello" --quit
wait_for 10 bash -c "! gdbus call --session --dest org.freedesktop.DBus --object-path /org/freedesktop/DBus \
    --method org.freedesktop.DBus.NameHasOwner $APP_ID | grep -q true" || fail "hello --quit sans effet"
setsid "$BIN_DIR/hello" --background >"$WORK/hello-3.0.log" 2>&1 < /dev/null &
NEXT_DIR="$APP_ROOT/$NEXT"
# Première vérification 8 s après le lancement, puis téléchargement, stage, install.sh --update.
wait_for 90 link_points_to "$NEXT_DIR/bin/hello" || { cat "$WORK/hello-3.0.log" >&2; fail "l'updater C++ n'a pas installé $NEXT"; }
wait_for 30 owner_exe_in "$NEXT_DIR" || fail "$NEXT ne s'est pas relancée"
ok "l'updater C++ installe $NEXT et la relance"

"$BIN_DIR/hello" --quit
wait_for 10 bash -c "! gdbus call --session --dest org.freedesktop.DBus --object-path /org/freedesktop/DBus \
    --method org.freedesktop.DBus.NameHasOwner $APP_ID | grep -q true" || fail "hello --quit sans effet"
[[ "$(cd "$XDG_DATA_HOME/hello" && sha256sum usage.json chats.json clipboard/*)" == \
   "$(grep -v ' clipboard.json$' <<<"$SUMS")" ]] || fail "frécence ou conversations modifiées par la 3.0"
python3 - "$XDG_CONFIG_HOME/hello/settings.json" "$XDG_DATA_HOME/hello/clipboard.json" <<'PY' || fail "données illisibles"
import json, sys
settings = json.load(open(sys.argv[1]))
assert settings.get("cleCinqInconnue") == "gardée", settings
assert any(e.get("text") == "Bonjour à toi" for e in json.load(open(sys.argv[2])))
PY
ok "après la 3.0 : réglages (clé inconnue gardée) et données relisibles"
