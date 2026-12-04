#!/usr/bin/env bash
# Captures de l'interface sans affichage (offscreen) : root-empty, root-results, actions, clipboard, apps.
# Usage : scripts/screens.sh [dossier de sortie]   (défaut : build/screens)
# Les données viennent d'un dossier temporaire : les vraies données de l'utilisateur ne sont jamais lues.
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
out="$(realpath -m "${1:-$root/build/screens}")"
hello="$root/build/hello"
[[ -x "$hello" ]] || { echo "Compiler d'abord : cmake --build build" >&2; exit 1; }
mkdir -p "$out"

tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/config/hello" "$tmp/data/hello"

# Fixture anonymisée : quelques apps courantes « récemment ouvertes » (absentes du système = ignorées).
now="$(date +%s)"
cat > "$tmp/data/hello/usage.json" <<JSON
{
 "app:org.kde.dolphin.desktop": {"count": 9, "first": $((now - 86400)), "last": $now, "recent": [$now]},
 "app:firefox.desktop": {"count": 8, "first": $((now - 86400)), "last": $((now - 60)), "recent": [$((now - 60))]},
 "app:org.kde.konsole.desktop": {"count": 7, "first": $((now - 86400)), "last": $((now - 120)), "recent": [$((now - 120))]},
 "app:systemsettings.desktop": {"count": 3, "first": $((now - 86400)), "last": $((now - 3600)), "recent": [$((now - 3600))]},
 "app:org.kde.kate.desktop": {"count": 2, "first": $((now - 86400)), "last": $((now - 7200)), "recent": [$((now - 7200))]}
}
JSON

status=0
for state in root-empty root-results actions clipboard apps; do
    if XDG_CONFIG_HOME="$tmp/config" XDG_DATA_HOME="$tmp/data" QT_QPA_PLATFORM=offscreen QT_QPA_PLATFORMTHEME=kde \
        "$hello" --selftest --screenshot "$state" --screenshot-dir "$out"; then
        echo "$out/$state.png"
    else
        echo "échec : $state" >&2
        status=1
    fi
done
exit "$status"
