# Hello pour Linux en C++ — design

Date : 2026-12-03 · Statut : à valider

## Intention

Refaire Hello pour Linux de zéro en C++ / Qt 6, en prenant **Vicinae** (lanceur façon Raycast, C++23 + QML)
comme modèle d'architecture. Hello reste un logiciel à part entière : son dépôt (`matthieuleconte1/HelloLinux`),
ses releases GitHub, sa mise à jour intégrée, son identité (sept peaux, frécence, IA). Ce n'est **pas** une fork
de Vicinae et Hello ne dépend pas de Vicinae à l'exécution.

Le chantier est mené par Claude en orchestrateur, qui confie les lots à des sous-agents Gemini (Antigravity,
`gemini-4-neon`), relit et intègre leur travail.

## Objectifs

- Parité fonctionnelle avec Hello Python 2.1.4 : tout ce que liste le README (recherche d'apps avec frécence et
  préfixes appris, grille d'apps, dossiers `cd`/`z`, shell `>`, `kill`/`port`/`ip`, presse-papiers, emoji,
  pipette, désinstallation, agent IA trois niveaux + conversations, commandes perso `{}`, panneau Plasma,
  stats, focus, réglages, zone de notification, sept peaux avec leurs animations et la Nuit, icônes au trait
  XDoG, rendu Markdown + LaTeX maison).
- Même comportement clavier (↑↓, ↵, Ctrl ↵, Alt ↵, ⇧ ↵, Échap, double Échap IA, Ctrl W, Ctrl ,).
- Mêmes plateformes : Wayland, Plasma 6 (cible principale), GNOME, Hyprland, Sway.
- Démarrage et ouverture du panneau plus rapides que la version Python.

## Non-objectifs

- Pas de système d'extensions React/TypeScript comme Vicinae.
- Pas de portage macOS/Windows.
- Pas de nouvelles fonctions pendant la réécriture : parité d'abord.

## Anti-objectifs (échec même si « ça marche »)

- Un utilisateur actuel perd sa frécence, ses préfixes appris, son historique de presse-papiers, ses
  conversations ou ses réglages en passant à la version C++.
- Les Hello Python déjà installés ne reçoivent pas la version C++ par la mise à jour automatique.
- Du code de Vicinae recopié tel quel (Hello deviendrait GPL-3 sans l'avoir choisi). On s'inspire de
  l'architecture et des approches, on écrit le code.
- Les peaux deviennent des variantes de couleur d'un même thème : chacune garde typo, sélection, icônes et
  animations propres.

## Contraintes

- C++23, Qt 6 (QtQuick/QML pour l'affichage, C++ pour la logique), CMake. Qt 6.12 est présent sur la machine
  de dev (CachyOS).
- Vicinae est GPL-3 : référence en lecture seule, clonée hors du dépôt
  (`/tmp/claude-1000/…/scratchpad/ref/vicinae`, commit `ff0a1db`). Les briques à étudier : `src/server`
  (fenêtre, layer-shell via LayerShellQt, vues QML pilotées par des « view hosts » C++), `src/data-control-server`
  (presse-papiers Wayland), `src/lib/fuzzy`, `src/lib/xdgpp` (fichiers .desktop), `src/lib/common`.
- Les fichiers de données existants doivent être relus tels quels :
  `~/.config/hello/settings.json`, `~/.local/share/hello/usage.json`, `clipboard.json` + `clipboard/`,
  `chats.json`. Le format peut évoluer, mais la première version C++ lit l'ancien.
- La mise à jour Python (`hello/updater.py`) télécharge `Hello-linux-<version>.tar.gz` de la release `v<version>`,
  le décompresse dans `~/.local/share/hello/app/<version>` et lance `install.sh --update`. La première release C++
  doit respecter exactement ce contrat.

## Approches envisagées

1. **Fork de Vicinae** — écartée : Hello suivrait les versions de Vicinae et perdrait son propre canal de mise à jour.
2. **Hello en extensions/thèmes pour Vicinae** — écartée : même problème, et pas de contrôle des peaux/animations.
3. **Réécriture à neuf en C++/Qt, sur le modèle de Vicinae** — **choisie** : liberté totale sur l'identité et
   la licence, mise à jour Hello conservée ; coût : refaire les briques système (presse-papiers Wayland,
   raccourci global, layer-shell).
4. **Réécriture en recopiant des briques de Vicinae** — écartée : imposerait la GPL-3.

## Décisions prises (choix de Claude, à corriger si besoin)

- **Dépôt** : même dépôt, branche `cpp`. Le code C++ va dans `src/`, QML dans `src/qml/`, tests dans `tests/cpp/`.
  Le Python reste sur `main` jusqu'à la parité, puis est retiré dans le commit qui fusionne.
- **Architecture** (modèle Vicinae) : un `ApplicationContext` qui possède des services (Settings, Usage/frécence,
  Apps, Clipboard, Agent, Updater, Hotkey, Tray…) ; chaque écran est un *view host* C++ exposant
  `Q_PROPERTY`/`Q_INVOKABLE` à un composant QML ; une pile de vues pour Échap/retour.
- **Système** : LayerShellQt pour la fenêtre Wayland (repli fenêtre normale) ; raccourci via kglobalaccel en
  D-Bus sur Plasma, portail XDG GlobalShortcuts ailleurs, `hello --toggle` en dernier recours (même logique que
  `hotkey.py`) ; presse-papiers par protocole data-control (`ext-data-control-v1`, repli `wlr`) ; collage via
  ydotool comme aujourd'hui ; tray via StatusNotifierItem.
- **Peaux** : chaque peau = un jeu de jetons (couleurs, typo, rayons, densité) + composants QML de sélection et
  d'animation propres. Les valeurs viennent de `hello/styles.py` et `hello/motion.py`.
- **Markdown + LaTeX** : réécriture du moteur maison (`markdown.py`, `latex.py`, `ui_markdown.py`) en C++,
  rendu QML ; pas de dépendance LaTeX.
- **XDoG** : réimplémenté en C++ sur `QImage` (plus de numpy).
- **Agent IA** : mêmes moteurs externes (Hermes, Claude Code, Codex) lancés en sous-processus, même parseur
  d'événements JSON (`agent.py`, `engines.py`).
- **Distribution** (décidé avec Matthieu) : l'archive `Hello-linux-<version>.tar.gz` embarque le binaire **avec
  ses bibliothèques Qt** (QML, LayerShellQt, plugins de plateforme compris), façon AppImage, pour tourner sur
  toutes les distros que vise la 2.1.x, Ubuntu 24.04 compris. Le binaire est compilé sur une base ancienne
  (conteneur à glibc d'Ubuntu 22.04/24.04, Qt récent compilé ou installé dedans) pour que glibc et libstdc++
  suffisent partout. Les seuls besoins hors archive restent optionnels : wl-clipboard/ydotool comme aujourd'hui.
- **Dépendance manquante à la mise à jour** (décidé avec Matthieu) : la 3.0 s'installe quand même ; au lancement,
  elle affiche clairement ce qui manque et comment l'installer.
- **Sortie** (décidé avec Matthieu) : d'abord des préversions `3.0.0-beta.N` (reçues seulement par ceux qui ont
  activé les préversions). Matthieu valide à l'œil les sept peaux, la Nuit et les icônes au trait, puis la
  `3.0.0` sort pour tous.
- **Tests** : Qt Test ; on porte les tests Python (`tests/test_core.py`, `test_agent.py`, `test_markdown.py`,
  `test_icontrace.py`, `test_launchenv.py`) comme spécification de comportement.

- **Compatibilité des données dans les deux sens** (choix de Claude) : pendant toute la 3.x, la version C++
  réécrit `settings.json`, `usage.json`, `clipboard.json` et `chats.json` dans un format que la 2.1.x relit, et
  conserve les clés qu'elle ne connaît pas. Un retour à la version Python reste possible sans perte.
- **Passage de la 2.1.x à la 3.0** : l'updater Python (`stage()`) refuse une archive sans `hello/__init__.py`
  portant la bonne `__version__`. L'archive C++ contient donc ce fichier factice. Le `install.sh` C++ arrête
  l'instance Python en cours par son propre moyen (signal au processus, ou appel à l'IPC Python), sans compter
  sur le `--quit` du nouveau binaire.
- **Référence figée** : la parité vise la 2.1.4. Si des correctifs Python sortent sur `main` pendant la
  réécriture, ils sont reportés sur `cpp` lot par lot (choix de Claude).
- **Bureaux testés** : Plasma 6 sur la machine de dev ; GNOME, Hyprland et Sway en sessions imbriquées quand
  c'est possible, sinon vérifiés à la main avant la release (choix de Claude).

## Orchestration des sous-agents Gemini

- Mécanisme : `delegate_task` de T3 Code, fournisseur Antigravity, modèle `gemini-4-neon`, `isolation: worktree`.
  Chaque agent a un shell : il compile avec CMake et lance les tests Qt dans son worktree. Les tests qui ont
  besoin d'un affichage tournent avec `QT_QPA_PLATFORM=offscreen`.
- Vicinae est recloné au commit `ff0a1db` dans un dossier durable hors du dépôt
  (`~/Documents/Code/_ref/vicinae`), lisible par les agents.

- Lot 0 (Claude) : squelette CMake, `ApplicationContext`, pile de vues, une vue vide, CI de build et de tests,
  règles de code (reprises de `AGENTS.md` de Vicinae, adaptées) dans un `AGENTS.md` du dépôt.
- Lots suivants confiés à Gemini, chacun dans son worktree, avec : les fichiers Python de référence, les fichiers
  Vicinae à étudier, l'interdiction de recopier du code Vicinae, les tests à porter, le critère « build + tests
  verts ». Claude relit chaque lot avant de l'intégrer.
- Ordre et parallélisme décidés dans le plan. Découpage indicatif :
  1. Cœur : fenêtre layer-shell, champ de recherche, apps `.desktop` + Flatpak, recherche floue, frécence,
     préfixes appris, lancement (`launchenv`).
  2. Système : raccourci global, tray, autostart, CLI (`--toggle`, `--quit`, `--background`), updater, install.sh.
  3. Peaux + animations + Nuit.
  4. Presse-papiers, emoji, pipette/couleurs.
  5. Fichiers/`cd`/`z`, shell `>` et terminal, `kill`/`port`/`ip`, commandes perso, panneau Plasma, stats, focus.
  6. Désinstallation.
  7. Markdown + LaTeX.
  8. Agent IA et conversations.
  9. Grille d'apps et icônes au trait XDoG.
  10. Réglages.

## Laissé au builder

- Le découpage fin des lots, leur ordre et ce qui tourne en parallèle.
- Les noms de classes et de fichiers C++/QML.
- Le choix des bibliothèques secondaires (JSON : Qt ou glaze ; tests : Qt Test ou Catch2), tant qu'elles sont
  disponibles dans les dépôts Arch, Debian/Ubuntu récents et Fedora.
