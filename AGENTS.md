Hello pour Linux 3.0 est un lanceur façon Raycast écrit en C++23 avec Qt 6 : QML pour l'affichage, C++ pour la
logique. Ce fichier pose les règles générales ; pour le reste, lire le code existant.

## Compiler et tester

```sh
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build --output-on-failure
QT_QPA_PLATFORM=offscreen ./build/hello --selftest   # charge le QML, sort 0 sans avertissement
```

Les tests tournent sans affichage (`QT_QPA_PLATFORM=offscreen`, fixé par CTest) et pointent
`XDG_CONFIG_HOME` / `XDG_DATA_HOME` vers un `QTemporaryDir` : un test ne touche jamais aux vraies données.

## Ce qui fait foi

- Le comportement de **Hello Python 2.1.4** (`hello/`) : quand le plan ne fixe pas une valeur, celle du Python
  fait foi, textes compris, à l'identique.
- Les fichiers de données de la 2.1 (`settings.json`, `usage.json`, `clipboard.json` + `clipboard/`,
  `chats.json`) sont relus tels quels et réécrits dans un format que la 2.1 relit : écriture atomique
  (`.tmp` puis renommage, via `JsonStore::save`), JSON indenté d'un espace, UTF-8 non échappé, **clés inconnues
  conservées**. Un fichier illisible n'est jamais écrasé tant que rien n'a été modifié.
- Les textes de l'interface sont **en français**.

## Vicinae et Pond : lecture seule

Vicinae (`~/Documents/Code/_ref/vicinae`) et Pond sont sous GPL-3. On lit leur code pour comprendre une
approche, puis on écrit le nôtre. **Aucune copie** : ni fichier, ni fonction, ni bloc recopié ou paraphrasé
ligne à ligne, ni SVG, ni police.

## Séparation des rôles

QML sert uniquement à l'affichage : pas de logique métier dans les fichiers QML. De petites fonctions JavaScript
de présentation (mesures, survol…) sont acceptées.

Chaque écran suit le motif du *view host* : une classe C++ expose données et actions par `Q_PROPERTY` et
`Q_INVOKABLE`, un composant QML s'y lie. Rester pragmatique : pas d'aller-retour C++/QML pour deux lignes.

Les fonctions s'ajoutent par registres pour que les lots touchent des fichiers distincts :

- `ApplicationContext` possède tout (`settings()`, `registries()`, `launcher()`, `engine()`) et les services
  des lots (`addService<T>(std::unique_ptr<T>)`, `service<T>()`).
- Chaque lot expose une fonction `register<Lot>(ApplicationContext&)` appelée par `registerAll`
  (`src/register.cpp`, seul fichier partagé) : il y ajoute ses commandes, ses sources de la recherche racine
  (`RootSource`), ses modes (`Mode`) et ses services.
- Un objet C++ utile à QML est publié dans `register<Lot>()`, avant le chargement du QML, par
  `qmlRegisterSingletonInstance("Hello.Core", 1, 0, "<Nom>", &objet)`. Le cœur publie `Launcher` et `Settings`.

## Règles C++/Qt

- C++23. `#pragma once` dans chaque en-tête.
- Absence de valeur : `std::optional` plutôt qu'une valeur sentinelle (chaîne vide, -1…), sauf convention Qt
  établie. Un pointeur brut est déjà nullable.
- `std::array` plutôt qu'un tableau C (`std::to_array` pour l'initialiser).
- Symboles C : toujours préfixés `std::` avec l'en-tête `<c…>` (`std::size_t`, `std::getenv`…). Les symboles
  POSIX (`ssize_t`, `rename`…) restent sans préfixe.
- `constexpr` / `consteval` dès que possible.
- Pas de pointeur brut possédant, sauf modèle de propriété Qt (parent QObject) ou API C. Hors QObject : pointeurs
  intelligents standard.
- Un QObject se détruit par `deleteLater` ou par son parent, **jamais** par un `delete` écrit à la main.
- Éviter les copies implicites : vues non possédantes (`std::span`, `std::string_view`, `QStringView`),
  `std::move` quand c'est possible. Copier reste acceptable quand c'est le plus sûr.
- Conteneurs : STL en interne plutôt que leurs équivalents Qt. `QString` / `QVariant` / `QJsonValue` à la
  frontière Qt (QML, fichiers JSON, signaux). `reserve` les `std::vector` et `emplace_back`.
- `<ranges>` quand c'est lisible ; sinon boucles `for` sur intervalle.
- Casts : éviter `static_cast` entre classes liées par héritage ; `dynamic_cast` en filet de sécurité, et même
  lui signale souvent un défaut de polymorphisme.
- **Pas d'état global mutable** : ni variable de fichier dans un espace de noms anonyme, ni `static` local
  modifiable. L'état appartient à un objet au propriétaire clair (un service, le contexte, un view host). Les
  tables immuables (`constexpr`, `static const`) sont permises.
- **Injection par constructeur** : une classe reçoit ce dont elle a besoin (un service, le contexte) par son
  constructeur ou ses paramètres, jamais par un singleton.
- Plateformes : macros Qt `Q_OS_*` uniquement. On utilise les API natives (D-Bus, portails XDG, protocoles
  Wayland) plutôt que des contournements.

## Style

- Classes QObject : `Q_OBJECT`, `Q_PROPERTY`, `Q_INVOKABLE` et `signals` en tête de classe, dans cet ordre.
- Commentaires rares, en français, seulement quand ils apportent quelque chose.
- Includes : en-têtes système avant les en-têtes locaux.
- Constantes `constexpr` / `static const` en `UPPER_SNAKE_CASE`.
- Fichiers en `snake_case` (`launcher_model.cpp`), classes en `PascalCase`, tests `<Classe>Test.cpp`.
- **`clang-format` à la fin de chaque session** sur tous les fichiers C++ touchés :
  `clang-format -i $(git ls-files 'src/*.cpp' 'src/*.hpp' 'tests/cpp/*.cpp')`.

## QML

- Le QML doit charger sans avertissement (`hello --selftest`) et passer `qmllint` autant que possible.
- JavaScript en syntaxe ES6. Peu de logique : présentation seulement.
- Couleurs, rayons, tailles et polices viennent du singleton `Theme` ; aucune valeur en dur dans les composants.
- Nouveau fichier QML : l'ajouter à `QML_FILES` dans `src/qml/CMakeLists.txt` (module `Hello`, plugin statique ;
  le `qmldir` est généré). Un fichier dans un sous-dossier (`src/qml/features/…`) écrit `import Hello` pour voir
  `Theme` et les composants communs, et `import Hello.Core` pour `Launcher` / `Settings`.

## Tests

- Qt Test, un exécutable par classe (`tests/cpp/<Classe>Test.cpp`), déclaré dans `tests/cpp/CMakeLists.txt`
  par `hello_add_test(<Classe>Test)`.
- TDD : le test d'abord, le voir échouer, puis le code.
- Les cas portés des tests Python (`tests/test_*.py`) gardent leurs valeurs attendues.
