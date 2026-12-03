#include "core/kind_icons.hpp"

#include <array>
#include <cstddef>

namespace hello {

namespace {

struct KindInfo {
    const char* icon;
    const char* label;
    const char* title;
};

// Dans l'ordre de l'enum ItemKind.
constexpr auto KINDS = std::to_array<KindInfo>({
    {"hello-apps-symbolic", "app", "Application"},
    {"hello-text-symbolic", "texte", "Texte"},
    {"hello-link-symbolic", "lien", "Lien"},
    {"hello-image-symbolic", "image", "Image"},
    {"hello-file-symbolic", "fichier", "Fichier"},
    {"hello-folder-symbolic", "dossier", "Dossier"},
    {"hello-terminal-symbolic", "terminal", "Terminal"},
    {"hello-process-symbolic", "processus", "Processus"},
    {"hello-port-symbolic", "port", "Port"},
    {"hello-palette-symbolic", "couleur", "Couleur"},
    {"hello-emoji-symbolic", "emoji", "Emoji"},
    {"hello-sparkle-symbolic", "IA", "IA"},
    {"hello-command-symbolic", "commande", "Commande"},
    {"hello-settings-symbolic", "réglage", "Réglage"},
    {"hello-command-symbolic", "commande", "Commande"},
});

static_assert(KINDS.size() == static_cast<std::size_t>(ItemKind::Custom) + 1);

constexpr const KindInfo& info(ItemKind kind) {
    return KINDS[static_cast<std::size_t>(kind)];
}

} // namespace

QString kindIcon(ItemKind kind) {
    return QString::fromLatin1(info(kind).icon);
}

QString kindLabel(ItemKind kind) {
    return QString::fromUtf8(info(kind).label);
}

QString kindTitle(ItemKind kind) {
    return QString::fromUtf8(info(kind).title);
}

QString rowGlyph(const Item& item) {
    const bool commandLike =
        item.kind == ItemKind::Command || item.kind == ItemKind::Setting || item.kind == ItemKind::Custom;
    if (commandLike && item.icon.kind == Icon::Symbol && !item.icon.name.isEmpty()) return item.icon.name;
    return kindIcon(item.kind);
}

} // namespace hello
