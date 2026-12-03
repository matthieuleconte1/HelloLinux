#pragma once

#include <QString>
#include <QStringView>
#include <memory>
#include <optional>
#include <variant>
#include <vector>

namespace hello::latex {

// Classes d'espacement TeX (None : transparent, par exemple une espace explicite).
enum class AtomClass {
    None,
    Ord,
    Op,
    Bin,
    Rel,
    Open,
    Close,
    Punct,
};

enum class CellAlign {
    Left,
    Center,
    Right,
};

struct Node;
using NodePtr = std::unique_ptr<Node>;

struct AtomNode {
    QString text;
    AtomClass cls = AtomClass::Ord;
};

struct TextNode {
    QString text;
};

struct SpaceNode {
    double em = 0.0;
};

struct RowNode {
    std::vector<Node> nodes;
};

struct FracNode {
    NodePtr num;
    NodePtr den;
    bool bar = true;
};

struct RootNode {
    NodePtr radicand;
    NodePtr index; // nul pour une racine carrée
};

struct ScriptsNode {
    NodePtr base;
    NodePtr sup;
    NodePtr sub;
};

struct OpNode {
    QString name;
    bool isSymbol = false;
    bool limits = false;
};

struct FencedNode {
    QString left;
    NodePtr inner;
    QString right;
};

struct AccentNode {
    NodePtr base;
    QString kind;
};

struct TableNode {
    std::vector<std::vector<Node>> rows;
    std::vector<CellAlign> align;
    QString left;
    QString right;
    double columnGap = 0.0;
};

struct Node {
    using Variant = std::variant<AtomNode, TextNode, SpaceNode, RowNode, FracNode, RootNode, ScriptsNode,
                                 OpNode, FencedNode, AccentNode, TableNode>;
    Variant value;

    Node();
    template <class T>
        requires(!std::same_as<std::remove_cvref_t<T>, Node>)
    Node(T&& v) : value(std::forward<T>(v)) {}
    Node(Node&&) noexcept = default;
    Node& operator=(Node&&) noexcept = default;
    ~Node() = default;
};

AtomClass nodeClass(const Node& node);
bool isIntegralSymbol(QStringView symbol);

struct ParseResult {
    Node root;
    bool overflow = false; // profondeur maximale dépassée -> repli texte brut
};

ParseResult parse(QStringView latex);

// Formule simple écrite en caractères Unicode (𝑥² + 𝑦₁ ≤ 𝛼) ; nullopt si elle doit être composée.
std::optional<QString> plain(QStringView latex);

} // namespace hello::latex
