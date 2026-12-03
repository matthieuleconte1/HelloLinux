#pragma once

#include <QString>
#include <QVariant>
#include <functional>
#include <optional>

namespace hello {

struct Action {
    QString title;
    std::function<void()> run;
};

// ("symbol", nom, couleur) et ("gicon", …) du Python : Symbol = icône hello-*-symbolic teintée, Theme = icône
// du thème (apps), File = icône du type d'un fichier, Image = vignette d'une image, Text = caractère
// (emoji…).
struct Icon {
    enum Kind { Symbol, Theme, File, Image, Text } kind = Symbol;
    QString name;
    QString color;

    static Icon symbol(QString name, QString color = QStringLiteral("#8E8E93"));
    static Icon theme(QString name);
    static QString kindName(Kind kind);
};

enum class ItemKind {
    App,
    Text,
    Link,
    Image,
    File,
    Folder,
    Terminal,
    Process,
    Port,
    Color,
    Emoji,
    Agent,
    Command,
    Setting,
    Custom
};

// Miroir de model.py:Item ; `kind` choisit l'icône fine de la ligne.
struct Item {
    QString id, title;
    Icon icon;
    Action primary;
    ItemKind kind = ItemKind::Command;
    std::optional<QString> subtitle, section, accessory, completion, copyText;
    std::optional<Action> secondary, tertiary, remove;
    std::optional<bool> checked;
    QVariant preview;
};

// Miroir de model.py:Command.
struct Command {
    QString id, title, subtitle, keywords;
    Icon icon;
    std::function<void()> action;
    bool suggested = false;
    QString actionTitle = QStringLiteral("Ouvrir");
    std::optional<Action> secondary;
};

} // namespace hello
