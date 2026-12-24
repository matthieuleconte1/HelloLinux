"""Raccourci global sur Cinnamon, dont le portail ne propose pas GlobalShortcuts.

Hello s'inscrit parmi les raccourcis personnalisés du bureau (Paramètres système › Clavier › Raccourcis) avec
la commande « hello --toggle ». Le raccourci marche donc même quand Hello ne tourne pas : il le lance.
`python3 -m hello.cinnamon remove` le retire (désinstallation)."""
import os
import shlex
import sys

from gi.repository import Gio

SCHEMA = "org.cinnamon.desktop.keybindings"
CUSTOM = SCHEMA + ".custom-keybinding"
PATH = "/org/cinnamon/desktop/keybindings/custom-keybindings/"
# Cinnamon ne surveille que « custom-list », pas les combinaisons : ses Paramètres ajoutent ou retirent cette
# entrée pour forcer la relecture.
DUMMY = "__dummy__"

MODIFIERS = {"SHIFT": "<Shift>", "CTRL": "<Control>", "ALT": "<Alt>", "LOGO": "<Super>"}
NAMES = {"shift": "Maj", "control": "Ctrl", "ctrl": "Ctrl", "primary": "Ctrl", "alt": "Alt", "mod1": "Alt",
         "super": "Super", "mod4": "Super"}


# MARK: - Combinaisons

def accelerator(trigger):
    """« ALT+space » → « <Alt>space »."""
    *mods, key = trigger.split("+")
    return "".join(MODIFIERS[m.upper()] for m in mods) + key


def _parts(accel):
    *mods, key = accel.replace("<", "").split(">")
    return [NAMES.get(m.lower(), m) for m in mods], key


def same(a, b):
    (mods_a, key_a), (mods_b, key_b) = _parts(a), _parts(b)
    return set(mods_a) == set(mods_b) and key_a.lower() == key_b.lower()


def label(accel):
    mods, key = _parts(accel)
    return " ".join(mods + ["Espace" if key.lower() == "space" else key.upper() if len(key) == 1 else key])


# MARK: - Liste des raccourcis personnalisés

def free_id(entries):
    """Premier « customN » libre. Les Paramètres de Cinnamon lisent N comme un nombre : tout autre nom les
    ferait planter."""
    n = 0
    while f"custom{n}" in entries:
        n += 1
    return f"custom{n}"


def touched(entries):
    """La même liste, écrite autrement, pour que Cinnamon la relise."""
    return [e for e in entries if e != DUMMY] if DUMMY in entries else entries + [DUMMY]


def is_ours(command):
    """« …/hello --toggle », y compris un raccourci créé à la main."""
    try:
        words = shlex.split(command)
    except ValueError:
        return False
    return len(words) == 2 and os.path.basename(words[0]) == "hello" and words[1] == "--toggle"


def toggle_command():
    # Le lanceur de ~/.local/bin suit les mises à jour ; sinon celui du dossier de Hello.
    installed = os.path.join(os.path.expanduser("~"), ".local", "bin", "hello")
    launcher = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "bin", "hello")
    executable = installed if os.path.exists(installed) else launcher if os.path.exists(launcher) else "hello"
    return shlex.quote(executable) + " --toggle"


# MARK: - Bureau

def _schema(name):
    source = Gio.SettingsSchemaSource.get_default()
    return source.lookup(name, True) if source else None


def available():
    return ("cinnamon" in os.environ.get("XDG_CURRENT_DESKTOP", "").lower()
            and _schema(SCHEMA) is not None and _schema(CUSTOM) is not None)


def _entry(name):
    return Gio.Settings.new_with_path(CUSTOM, PATH + name + "/")


def _find(entries):
    return next((e for e in entries if e != DUMMY and is_ours(_entry(e).get_string("command"))), None)


def binding():
    """Combinaison inscrite pour Hello, None s'il n'y en a pas."""
    name = _find(Gio.Settings.new(SCHEMA).get_strv("custom-list"))
    keys = _entry(name).get_strv("binding") if name else []
    return keys[0] if keys else None


def take(trigger):
    """Donne `trigger` à Hello, en le retirant à l'action de Cinnamon qui l'utilise (Alt Espace : le menu de
    la fenêtre). Renvoie True si le raccourci est inscrit."""
    accel = accelerator(trigger)
    _release(accel)
    parent = Gio.Settings.new(SCHEMA)
    entries = parent.get_strv("custom-list")
    name = _find(entries)
    if name is None:
        name = free_id(entries)
        entries.append(name)
    entry = _entry(name)
    entry.set_string("name", "Hello")
    entry.set_string("command", toggle_command())
    entry.set_strv("binding", [accel])
    # L'entrée doit être complète avant que Cinnamon ne relise la liste.
    Gio.Settings.sync()
    parent.set_strv("custom-list", touched(entries))
    Gio.Settings.sync()
    return binding() is not None


def _release(accel):
    for name in (SCHEMA, SCHEMA + ".wm", SCHEMA + ".media-keys"):
        schema = _schema(name)
        if schema is None:
            continue
        settings = Gio.Settings.new(name)
        for key in schema.list_keys():
            if key == "custom-list" or schema.get_key(key).get_value_type().dup_string() != "as":
                continue
            keys = settings.get_strv(key)
            kept = [k for k in keys if not k or not same(k, accel)]
            if kept != keys:
                settings.set_strv(key, kept)
    Gio.Settings.sync()


def remove():
    parent = Gio.Settings.new(SCHEMA)
    entries = parent.get_strv("custom-list")
    name = _find(entries)
    if name is None:
        return
    parent.set_strv("custom-list", touched([e for e in entries if e != name]))
    entry = _entry(name)
    for key in ("name", "command", "binding"):
        entry.reset(key)
    Gio.Settings.sync()


if __name__ == "__main__" and sys.argv[1:] == ["remove"] and available():
    remove()
