# Hello 3.0 : animations (conception courte)

Date : 2026-12-04 · Branche : `cpp`

## Pourquoi

Matthieu vient du Mac, où les apps bougent avec les ressorts de SwiftUI. À côté, la 3.0 paraît sèche dans
son ensemble : seuls l'ouverture/fermeture (fondu 150 ms), l'élargissement en mode grille et l'interrupteur des
réglages sont animés. La 2.1 avait un vrai système de mouvement (`hello/motion.py`, ressorts repris de
`Motion.swift`) qui s'est perdu dans la réécriture. Consigne : « le plus simple, d'autres bibliothèques si besoin ».

## Approches

1. **Natif Qt Quick** (retenue) : `Behavior`, `NumberAnimation`, `SpringAnimation`, animateurs du fil de rendu
   (`OpacityAnimator`, `XAnimator`, `YAnimator`), courbes Qt (les mêmes familles que anime.js : `OutBack`,
   `OutCubic`, `OutElastic`…). Aucune dépendance, fluide à 240 Hz, respecte les réglages.
2. anime.js dans le moteur JavaScript de QML (écartée) : il faudrait simuler `requestAnimationFrame` ; seule
   l'interpolation de valeurs marcherait (pas de CSS/SVG/DOM), et chaque image passerait par du JavaScript sur le
   fil de l'interface — saccades, la 2.1 avait déjà dû se battre pour tenir le 240 Hz.
3. Interface en page web pour utiliser anime.js (écartée) : réécrire toute l'interface.

Aucune bibliothèque externe n'est nécessaire ; anime.js (MIT) et `motion.py` servent de référence pour les
courbes, le décalage en cascade (`stagger`) et les ressorts.

## Ce qui bouge (parité 2.1, sensation SwiftUI)

- **Ouverture / fermeture** : fondu + glissement court en ressort (pas d'échelle animée : la 2.1 a mesuré que
  la re-rastérisation des glyphes fait chuter les images par seconde).
- **Hauteur du panneau** : la carte se déplie/replie en ressort quand le nombre de résultats change
  (2.1 : `Spring(0.31, 0.74)`), repart de sa vitesse si la cible change en route ; le contenu n'est pas remis
  en page à chaque image.
- **Sélection qui glisse** : le surlignage se déplace d'une ligne (ou tuile, ou case de grille) à l'autre en
  ressort, sans redessiner la liste.
- **Défilement doux** quand la sélection sort de la vue.
- **Arrivée en cascade** des lignes et du pied de page quand la liste change (décalage ~15–20 ms, plafonné aux
  premières lignes visibles), tuiles récentes comprises.
- **Changement d'écran** : entrer dans un mode glisse depuis la droite, revenir glisse depuis la gauche.
- **Menu d'actions** : apparition en ressort depuis son ancre (fondu + léger glissement).
- **Lancement d'une app** : effacement rapide du panneau (`launchEffects`).
- **Grille d'apps** : changement de page en ressort (existe à vérifier/harmoniser).
- **Retour au toucher** : survol/appui sur lignes, tuiles et boutons (teinte qui s'installe, pas instantanée).

## Réglages et accessibilité

- `animations=false` → toutes les durées à 0 (état final immédiat), y compris quand le bureau demande moins
  d'animations (KDE : `AnimationDurationFactor` de `kdeglobals` à 0 ; ailleurs la valeur Qt/portail disponible).
- `animationSpeed` divise les durées ; `motionIntensity` règle l'amplitude (distance de glissement,
  rebond des ressorts) : `subtle` / `normal` / `lively` comme la 2.1.
- Tous ces paramètres passent par des **jetons `Theme`** (durées, ressorts, amplitudes, décalage de cascade)
  calculés une fois côté C++ (`StyleService`) ; aucun composant n'écrit une durée en dur.
- Les captures `--screenshot` / `--selftest` restent déterministes (animations coupées ou attendues).

## Non-objectifs

- Les animations propres aux sept peaux (reflet, onde, encre…) : toujours hors 3.0.
- anime.js ou toute bibliothèque web.

## Laissé au constructeur

Le choix exact des primitives Qt par effet, les valeurs de ressort/courbe (partir de `motion.py` et
`styles.py:reveal_css`), le mécanisme du surlignage partagé, la détection « réduire les animations » hors KDE,
et les tests (jetons `Theme` en fonction des réglages ; `--selftest` sans avertissement).
