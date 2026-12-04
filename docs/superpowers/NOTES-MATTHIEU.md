# Notes pour Matthieu : Hello 3.0 en C++

Mis à jour au fil de la nuit du 3 décembre 2026. Le suivi détaillé, avec chaque revue, chaque décision et les
défauts mineurs reportés, est dans `.superpowers/sdd/2026-12-03-hello-cpp/progress.md` (non versionné, sur le PC).

## État

| Tâche | Qui | État |
|---|---|---|
| 0 · Squelette | Claude | ✅ fusionnée (emoji perdus dans les JSON : corrigé) |
| 1 · Recherche, frécence, apps | Gemini | ✅ fusionnée (apps fantômes, X-GNOME-FullName : corrigés) |
| 2 · Système et mise à jour | Claude → Gemini | ✅ fusionnée (extraction sécurisée sans liens/fichiers spéciaux, `DesktopActions` unifié dans `core`, `Updater` + `SingleInstance` durcis, `copyRequested` branché sur `DataControl::copyText`) |
| 3 · Design Pond | Claude | ✅ fusionnée (captures : carte, tuiles, icône d’action dans le champ, pilule ; licence OFL ajoutée) |
| 4 · Presse-papiers, emoji, couleurs | Gemini | ✅ fusionnée (tube Wayland bloquant côté écriture pour éviter les captures tronquées, confinement des chemins d'images dans `clipboard/` : corrigés) |
| 5 · Fichiers, shell, processus | Gemini | ✅ fusionnée (annuler une commande pouvait tuer plus tard un processus sans rapport ; Ctrl C ne marchait pas : corrigés) |
| 6 · Désinstallation | Gemini | ✅ fusionnée (un paquet système partait en silence avec -y : remis dans le terminal comme la 2.1) |
| 7 · Markdown et LaTeX | Gemini | ✅ fusionnée (𝔼, 𝒪 et emoji coupés en deux dans les formules : corrigé) |
| 8 · Agent IA | Claude → Gemini | ✅ fusionnée (moteurs Hermes/Claude/Codex, conversations 2.1, cache LRU LaTeX dette T7 ; annulation/timeout/groupe de processus, `leave()`, `cmd.chats`, garde `turns.empty()` et `QPointer` portails corrigés ; raccordée à `DesktopActions`, `Notifications`, `WindowController` et `Updater`) |
| 9 · Grille d'apps | Gemini | ✅ fusionnée (balayage horizontal, « une page par geste » et agrandissement de la fenêtre 72 % × 78 % jusqu'à 1180×800 comme la 2.1 : terminés) |
| 10 · Réglages | Gemini | ✅ fusionnée (fenêtre des réglages détruite trop tard à la sortie : corrigé) |
| 11 · Paquet, CI, install.sh | Claude | ✅ fusionnée, CI à confirmer (environnement de la 2.1 hérité à la relance, KWindowSystem embarqué pour le flou et le focus, extraction tar à travers un lien dans l’updater, test instable : corrigés ; aucune release) |
| 12 · Parité et bêta | toi + Claude | à faire |

## Ce qui t'attend

- La branche `cpp` est poussée sur GitHub. Aucune release n'a été créée, comme convenu.
- Les choses à regarder toi-même :
  - le panneau sous Plasma ;
  - Alt Espace (je n'ai pas touché à ta vraie configuration kglobalaccel) ;
  - la désinstallation d'une vraie app de test (les agents n'ont rien désinstallé).
- Le PC s'éteint à 4 h. Si des lots n'étaient pas finis à ce moment-là, ils sont listés ci-dessus comme « en cours ».
  Pour reprendre, dis-moi « reprends Hello 3.0 » : le journal de suivi dit où on en est.

## Cette nuit

Vers 3 h 15, les quotas Claude et Gemini ont été épuisés : les tâches 2, 4 et 9 se sont arrêtées en route.
Leur travail était sur le disque ; je l'ai commité en « WIP » dans leurs dossiers de travail au redémarrage
(13 h 09), puis je les ai relancées à partir de là.

## ⚠️ À vérifier : tes raccourcis KDE

Le 4 décembre vers 13 h 24, pendant ses vérifications, l'agent de la tâche 2 a lancé un KWin imbriqué
(un second compositeur à l'intérieur de ta session). Ce KWin a réécrit trois fichiers de ta vraie configuration :

- `~/.config/kglobalshortcutsrc` ;
- `~/.local/state/kglobalshortcutsstaterc` ;
- `~/.config/kwinoutputconfig.json`, où il a ajouté des entrées d'écran `Virtual-0`. Elles sont sans effet sur ta
  vraie session.

L'entrée de Hello est intacte (`Alt+Space`). Je n'avais pas de sauvegarde d'avant, donc je ne peux pas comparer le
reste. Regarde si un raccourci KDE te manque ; si tu as des instantanés Btrfs/snapper de `/home`, on peut les
comparer. Je n'ai rien touché pendant que le compositeur tournait.
