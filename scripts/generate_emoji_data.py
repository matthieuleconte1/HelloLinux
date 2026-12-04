#!/usr/bin/env python3
"""Génère data/emoji/{emoji,symbols,aliases}.json depuis hello/glyphs.py (Hello 2.1.4).

Les fichiers générés reproduisent à l'identique la liste des emoji, symboles, drapeaux
et alias français/anglais de la version Python.
"""
import json
import os
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT_DIR = ROOT / "data" / "emoji"


def main():
    # Pointer XDG_* vers un dossier jetable avant d'importer hello.*
    with tempfile.TemporaryDirectory(prefix="hello-gen-emoji-") as tmp:
        os.environ["XDG_CONFIG_HOME"] = os.path.join(tmp, "config")
        os.environ["XDG_DATA_HOME"] = os.path.join(tmp, "data")
        sys.path.insert(0, str(ROOT))

        from hello.glyphs import ALIASES, _build_emoji, _build_symbols

        emoji = [[g.id, g.char, g.name, g.key] for g in _build_emoji()]
        symbols = [[g.id, g.char, g.name, g.key] for g in _build_symbols()]

    OUT_DIR.mkdir(parents=True, exist_ok=True)
    for filename, payload in (
        ("emoji.json", emoji),
        ("symbols.json", symbols),
        ("aliases.json", ALIASES),
    ):
        path = OUT_DIR / filename
        with open(path, "w", encoding="utf-8") as f:
            json.dump(payload, f, ensure_ascii=False, separators=(",", ":"))
            f.write("\n")
        print(f"Écrit {path.relative_to(ROOT)} ({len(payload)} entrées)")


if __name__ == "__main__":
    main()
