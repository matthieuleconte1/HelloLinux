#include "text/latex_parser.hpp"

#include <QList>
#include <algorithm>
#include <array>
#include <optional>
#include <string_view>
#include <unordered_map>

namespace hello::latex {

namespace {

constexpr int MAX_PARSE_DEPTH = 64;

enum class Alphabet {
    Roman,
    Italic,
    Bold,
    BoldItalic,
    Sans,
    Blackboard,
    Script,
    Fraktur,
};

QString fromCodePoint(char32_t cp) {
    return QString::fromUcs4(&cp, 1);
}

qsizetype codePointCount(QStringView text) {
    qsizetype count = 0;
    for (qsizetype i = 0; i < text.size(); ++i) {
        if (text[i].isHighSurrogate() && i + 1 < text.size() && text[i + 1].isLowSurrogate()) ++i;
        ++count;
    }
    return count;
}

QString italicGreek(QStringView s) {
    if (s.isEmpty()) return {};
    constexpr QStringView GREEK_ORDER = u"αβγδεζηθικλμνξοπρςστυφχψω";
    const QChar c = s[0];
    const qsizetype idx = GREEK_ORDER.indexOf(c);
    if (idx >= 0) return fromCodePoint(0x1D6FCU + static_cast<char32_t>(idx));
    switch (c.unicode()) {
    case u'ϵ':
        return fromCodePoint(0x1D716U);
    case u'ϑ':
        return fromCodePoint(0x1D717U);
    case u'ϰ':
        return fromCodePoint(0x1D718U);
    case u'ϕ':
        return fromCodePoint(0x1D719U);
    case u'ϱ':
        return fromCodePoint(0x1D71AU);
    case u'ϖ':
        return fromCodePoint(0x1D71BU);
    default:
        return s.toString();
    }
}

const std::unordered_map<std::u16string_view, QStringView>& greekTable() {
    static const std::unordered_map<std::u16string_view, QStringView> TABLE = {
        {u"alpha", u"α"},    {u"beta", u"β"},       {u"gamma", u"γ"},   {u"delta", u"δ"},
        {u"epsilon", u"ϵ"},  {u"varepsilon", u"ε"}, {u"zeta", u"ζ"},    {u"eta", u"η"},
        {u"theta", u"θ"},    {u"vartheta", u"ϑ"},   {u"iota", u"ι"},    {u"kappa", u"κ"},
        {u"varkappa", u"ϰ"}, {u"lambda", u"λ"},     {u"mu", u"μ"},      {u"nu", u"ν"},
        {u"xi", u"ξ"},       {u"omicron", u"ο"},    {u"pi", u"π"},      {u"varpi", u"ϖ"},
        {u"rho", u"ρ"},      {u"varrho", u"ϱ"},     {u"sigma", u"σ"},   {u"varsigma", u"ς"},
        {u"tau", u"τ"},      {u"upsilon", u"υ"},    {u"phi", u"ϕ"},     {u"varphi", u"φ"},
        {u"chi", u"χ"},      {u"psi", u"ψ"},        {u"omega", u"ω"},   {u"Gamma", u"Γ"},
        {u"Delta", u"Δ"},    {u"Theta", u"Θ"},      {u"Lambda", u"Λ"},  {u"Xi", u"Ξ"},
        {u"Pi", u"Π"},       {u"Sigma", u"Σ"},      {u"Upsilon", u"Υ"}, {u"Phi", u"Φ"},
        {u"Psi", u"Ψ"},      {u"Omega", u"Ω"},
    };
    return TABLE;
}

struct SymbolEntry {
    QStringView glyph;
    AtomClass cls;
};

const std::unordered_map<std::u16string_view, SymbolEntry>& symbolTable() {
    static const std::unordered_map<std::u16string_view, SymbolEntry> TABLE = {
        // Opérations
        {u"pm", {u"±", AtomClass::Bin}},
        {u"mp", {u"∓", AtomClass::Bin}},
        {u"times", {u"×", AtomClass::Bin}},
        {u"div", {u"÷", AtomClass::Bin}},
        {u"cdot", {u"⋅", AtomClass::Bin}},
        {u"ast", {u"∗", AtomClass::Bin}},
        {u"star", {u"⋆", AtomClass::Bin}},
        {u"circ", {u"∘", AtomClass::Bin}},
        {u"bullet", {u"∙", AtomClass::Bin}},
        {u"oplus", {u"⊕", AtomClass::Bin}},
        {u"ominus", {u"⊖", AtomClass::Bin}},
        {u"otimes", {u"⊗", AtomClass::Bin}},
        {u"odot", {u"⊙", AtomClass::Bin}},
        {u"cup", {u"∪", AtomClass::Bin}},
        {u"cap", {u"∩", AtomClass::Bin}},
        {u"setminus", {u"∖", AtomClass::Bin}},
        {u"wedge", {u"∧", AtomClass::Bin}},
        {u"land", {u"∧", AtomClass::Bin}},
        {u"vee", {u"∨", AtomClass::Bin}},
        {u"lor", {u"∨", AtomClass::Bin}},
        {u"sqcup", {u"⊔", AtomClass::Bin}},
        {u"sqcap", {u"⊓", AtomClass::Bin}},
        {u"dagger", {u"†", AtomClass::Bin}},
        {u"amalg", {u"⨿", AtomClass::Bin}},
        // Relations
        {u"leq", {u"≤", AtomClass::Rel}},
        {u"le", {u"≤", AtomClass::Rel}},
        {u"geq", {u"≥", AtomClass::Rel}},
        {u"ge", {u"≥", AtomClass::Rel}},
        {u"neq", {u"≠", AtomClass::Rel}},
        {u"ne", {u"≠", AtomClass::Rel}},
        {u"approx", {u"≈", AtomClass::Rel}},
        {u"equiv", {u"≡", AtomClass::Rel}},
        {u"sim", {u"∼", AtomClass::Rel}},
        {u"simeq", {u"≃", AtomClass::Rel}},
        {u"cong", {u"≅", AtomClass::Rel}},
        {u"propto", {u"∝", AtomClass::Rel}},
        {u"ll", {u"≪", AtomClass::Rel}},
        {u"gg", {u"≫", AtomClass::Rel}},
        {u"leqslant", {u"⩽", AtomClass::Rel}},
        {u"geqslant", {u"⩾", AtomClass::Rel}},
        {u"prec", {u"≺", AtomClass::Rel}},
        {u"succ", {u"≻", AtomClass::Rel}},
        {u"preceq", {u"⪯", AtomClass::Rel}},
        {u"succeq", {u"⪰", AtomClass::Rel}},
        {u"in", {u"∈", AtomClass::Rel}},
        {u"notin", {u"∉", AtomClass::Rel}},
        {u"ni", {u"∋", AtomClass::Rel}},
        {u"subset", {u"⊂", AtomClass::Rel}},
        {u"supset", {u"⊃", AtomClass::Rel}},
        {u"subseteq", {u"⊆", AtomClass::Rel}},
        {u"supseteq", {u"⊇", AtomClass::Rel}},
        {u"subsetneq", {u"⊊", AtomClass::Rel}},
        {u"perp", {u"⊥", AtomClass::Rel}},
        {u"parallel", {u"∥", AtomClass::Rel}},
        {u"mid", {u"∣", AtomClass::Rel}},
        {u"nmid", {u"∤", AtomClass::Rel}},
        {u"models", {u"⊨", AtomClass::Rel}},
        {u"vdash", {u"⊢", AtomClass::Rel}},
        {u"coloneqq", {u"≔", AtomClass::Rel}},
        {u"doteq", {u"≐", AtomClass::Rel}},
        {u"asymp", {u"≍", AtomClass::Rel}},
        {u"to", {u"→", AtomClass::Rel}},
        {u"rightarrow", {u"→", AtomClass::Rel}},
        {u"leftarrow", {u"←", AtomClass::Rel}},
        {u"gets", {u"←", AtomClass::Rel}},
        {u"leftrightarrow", {u"↔", AtomClass::Rel}},
        {u"Rightarrow", {u"⇒", AtomClass::Rel}},
        {u"Leftarrow", {u"⇐", AtomClass::Rel}},
        {u"Leftrightarrow", {u"⇔", AtomClass::Rel}},
        {u"implies", {u"⟹", AtomClass::Rel}},
        {u"impliedby", {u"⟸", AtomClass::Rel}},
        {u"iff", {u"⟺", AtomClass::Rel}},
        {u"mapsto", {u"↦", AtomClass::Rel}},
        {u"longrightarrow", {u"⟶", AtomClass::Rel}},
        {u"longleftarrow", {u"⟵", AtomClass::Rel}},
        {u"longmapsto", {u"⟼", AtomClass::Rel}},
        {u"Longrightarrow", {u"⟹", AtomClass::Rel}},
        {u"Longleftrightarrow", {u"⟺", AtomClass::Rel}},
        {u"uparrow", {u"↑", AtomClass::Rel}},
        {u"downarrow", {u"↓", AtomClass::Rel}},
        {u"nearrow", {u"↗", AtomClass::Rel}},
        {u"searrow", {u"↘", AtomClass::Rel}},
        {u"hookrightarrow", {u"↪", AtomClass::Rel}},
        {u"rightleftharpoons", {u"⇌", AtomClass::Rel}},
        {u"xrightarrow", {u"⟶", AtomClass::Rel}},
        // Symboles
        {u"infty", {u"∞", AtomClass::Ord}},
        {u"partial", {u"∂", AtomClass::Ord}},
        {u"nabla", {u"∇", AtomClass::Ord}},
        {u"forall", {u"∀", AtomClass::Ord}},
        {u"exists", {u"∃", AtomClass::Ord}},
        {u"nexists", {u"∄", AtomClass::Ord}},
        {u"emptyset", {u"∅", AtomClass::Ord}},
        {u"varnothing", {u"∅", AtomClass::Ord}},
        {u"neg", {u"¬", AtomClass::Ord}},
        {u"lnot", {u"¬", AtomClass::Ord}},
        {u"angle", {u"∠", AtomClass::Ord}},
        {u"triangle", {u"△", AtomClass::Ord}},
        {u"hbar", {u"ℏ", AtomClass::Ord}},
        {u"ell", {u"ℓ", AtomClass::Ord}},
        {u"Re", {u"ℜ", AtomClass::Ord}},
        {u"Im", {u"ℑ", AtomClass::Ord}},
        {u"aleph", {u"ℵ", AtomClass::Ord}},
        {u"wp", {u"℘", AtomClass::Ord}},
        {u"prime", {u"′", AtomClass::Ord}},
        {u"degree", {u"°", AtomClass::Ord}},
        {u"dots", {u"…", AtomClass::Ord}},
        {u"ldots", {u"…", AtomClass::Ord}},
        {u"cdots", {u"⋯", AtomClass::Ord}},
        {u"vdots", {u"⋮", AtomClass::Ord}},
        {u"ddots", {u"⋱", AtomClass::Ord}},
        {u"therefore", {u"∴", AtomClass::Rel}},
        {u"because", {u"∵", AtomClass::Rel}},
        {u"top", {u"⊤", AtomClass::Ord}},
        {u"bot", {u"⊥", AtomClass::Ord}},
        {u"square", {u"□", AtomClass::Ord}},
        {u"Box", {u"□", AtomClass::Ord}},
        {u"checkmark", {u"✓", AtomClass::Ord}},
        {u"clubsuit", {u"♣", AtomClass::Ord}},
        {u"heartsuit", {u"♡", AtomClass::Ord}},
        {u"spadesuit", {u"♠", AtomClass::Ord}},
        {u"diamondsuit", {u"♢", AtomClass::Ord}},
        {u"imath", {u"𝚤", AtomClass::Ord}},
        {u"jmath", {u"𝚥", AtomClass::Ord}},
        {u"dag", {u"†", AtomClass::Ord}},
        {u"S", {u"§", AtomClass::Ord}},
        {u"P", {u"¶", AtomClass::Ord}},
        {u"langle", {u"⟨", AtomClass::Open}},
        {u"rangle", {u"⟩", AtomClass::Close}},
        {u"lfloor", {u"⌊", AtomClass::Open}},
        {u"rfloor", {u"⌋", AtomClass::Close}},
        {u"lceil", {u"⌈", AtomClass::Open}},
        {u"rceil", {u"⌉", AtomClass::Close}},
        {u"lbrace", {u"{", AtomClass::Open}},
        {u"rbrace", {u"}", AtomClass::Close}},
        {u"vert", {u"|", AtomClass::Ord}},
        {u"lvert", {u"|", AtomClass::Open}},
        {u"rvert", {u"|", AtomClass::Close}},
        {u"Vert", {u"‖", AtomClass::Ord}},
        {u"colon", {u":", AtomClass::Punct}},
        {u"backslash", {u"∖", AtomClass::Ord}},
    };
    return TABLE;
}

const std::unordered_map<std::u16string_view, QStringView>& bigOperatorTable() {
    static const std::unordered_map<std::u16string_view, QStringView> TABLE = {
        {u"sum", u"∑"},       {u"prod", u"∏"},    {u"coprod", u"∐"}, {u"int", u"∫"},      {u"iint", u"∬"},
        {u"iiint", u"∭"},     {u"oint", u"∮"},    {u"bigcup", u"⋃"}, {u"bigcap", u"⋂"},   {u"bigoplus", u"⨁"},
        {u"bigotimes", u"⨂"}, {u"bigodot", u"⨀"}, {u"bigvee", u"⋁"}, {u"bigwedge", u"⋀"}, {u"bigsqcup", u"⨆"},
    };
    return TABLE;
}

bool isFunctionName(std::u16string_view name) {
    static constexpr std::array<std::u16string_view, 40> FUNCTIONS = {
        u"sin",  u"cos",  u"tan",  u"cot",  u"sec", u"csc",  u"arcsin", u"arccos", u"arctan", u"sinh",
        u"cosh", u"tanh", u"coth", u"log",  u"ln",  u"lg",   u"exp",    u"det",    u"dim",    u"ker",
        u"deg",  u"gcd",  u"arg",  u"min",  u"max", u"sup",  u"inf",    u"lim",    u"liminf", u"limsup",
        u"Pr",   u"hom",  u"mod",  u"bmod", u"tr",  u"rank", u"sgn",    u"argmax", u"argmin",
    };
    return std::ranges::find(FUNCTIONS, name) != FUNCTIONS.end();
}

bool isLimitFunction(std::u16string_view name) {
    static constexpr std::array<std::u16string_view, 12> LIMITS = {
        u"lim", u"liminf", u"limsup", u"max", u"min",    u"sup",
        u"inf", u"det",    u"gcd",    u"Pr",  u"argmax", u"argmin",
    };
    return std::ranges::find(LIMITS, name) != LIMITS.end();
}

const std::unordered_map<std::u16string_view, double>& spaceTable() {
    static const std::unordered_map<std::u16string_view, double> TABLE = {
        {u",", 3.0 / 18.0},
        {u"thinspace", 3.0 / 18.0},
        {u":", 4.0 / 18.0},
        {u">", 4.0 / 18.0},
        {u"medspace", 4.0 / 18.0},
        {u";", 5.0 / 18.0},
        {u"thickspace", 5.0 / 18.0},
        {u"!", -3.0 / 18.0},
        {u"negthinspace", -3.0 / 18.0},
        {u" ", 0.25},
        {u"enspace", 0.5},
        {u"quad", 1.0},
        {u"qquad", 2.0},
    };
    return TABLE;
}

const std::unordered_map<std::u16string_view, QStringView>& delimiterTable() {
    static const std::unordered_map<std::u16string_view, QStringView> TABLE = {
        {u"{", u"{"},      {u"}", u"}"},      {u"|", u"‖"},      {u"lbrace", u"{"}, {u"rbrace", u"}"},
        {u"langle", u"⟨"}, {u"rangle", u"⟩"}, {u"vert", u"|"},   {u"lvert", u"|"},  {u"rvert", u"|"},
        {u"Vert", u"‖"},   {u"lVert", u"‖"},  {u"rVert", u"‖"},  {u"lfloor", u"⌊"}, {u"rfloor", u"⌋"},
        {u"lceil", u"⌈"},  {u"rceil", u"⌉"},  {u"lbrack", u"["}, {u"rbrack", u"]"},
    };
    return TABLE;
}

std::pair<QString, QString> matrixFences(QStringView env) {
    if (env == u"pmatrix") return {QStringLiteral("("), QStringLiteral(")")};
    if (env == u"bmatrix") return {QStringLiteral("["), QStringLiteral("]")};
    if (env == u"Bmatrix") return {QStringLiteral("{"), QStringLiteral("}")};
    if (env == u"vmatrix") return {QStringLiteral("|"), QStringLiteral("|")};
    if (env == u"Vmatrix") return {QStringLiteral("‖"), QStringLiteral("‖")};
    return {};
}

QString shiftAscii(QChar ch, std::optional<char32_t> upper, std::optional<char32_t> lower,
                   std::optional<char32_t> digit = std::nullopt) {
    const ushort o = ch.unicode();
    if (o >= 65 && o <= 90 && upper) return fromCodePoint(*upper + (o - 65U));
    if (o >= 97 && o <= 122 && lower) return fromCodePoint(*lower + (o - 97U));
    if (o >= 48 && o <= 57 && digit) return fromCodePoint(*digit + (o - 48U));
    return QString(ch);
}

QString styleLetter(QChar c, Alphabet alpha) {
    switch (alpha) {
    case Alphabet::Roman:
        return QString(c);
    case Alphabet::Italic:
        if (c == u'h') return QStringLiteral("ℎ");
        return shiftAscii(c, 0x1D434U, 0x1D44EU);
    case Alphabet::Bold:
        return shiftAscii(c, 0x1D400U, 0x1D41AU, 0x1D7CEU);
    case Alphabet::BoldItalic:
        return shiftAscii(c, 0x1D468U, 0x1D482U);
    case Alphabet::Sans:
        return shiftAscii(c, 0x1D5A0U, 0x1D5BAU);
    case Alphabet::Blackboard:
        switch (c.unicode()) {
        case u'C':
            return QStringLiteral("ℂ");
        case u'H':
            return QStringLiteral("ℍ");
        case u'N':
            return QStringLiteral("ℕ");
        case u'P':
            return QStringLiteral("ℙ");
        case u'Q':
            return QStringLiteral("ℚ");
        case u'R':
            return QStringLiteral("ℝ");
        case u'Z':
            return QStringLiteral("ℤ");
        default:
            return shiftAscii(c, 0x1D538U, 0x1D552U);
        }
    case Alphabet::Script:
        switch (c.unicode()) {
        case u'B':
            return QStringLiteral("ℬ");
        case u'E':
            return QStringLiteral("ℰ");
        case u'F':
            return QStringLiteral("ℱ");
        case u'H':
            return QStringLiteral("ℋ");
        case u'I':
            return QStringLiteral("ℐ");
        case u'L':
            return QStringLiteral("ℒ");
        case u'M':
            return QStringLiteral("ℳ");
        case u'R':
            return QStringLiteral("ℛ");
        case u'e':
            return QStringLiteral("ℯ");
        case u'g':
            return QStringLiteral("ℊ");
        case u'o':
            return QStringLiteral("ℴ");
        default:
            return shiftAscii(c, 0x1D49CU, 0x1D4B6U);
        }
    case Alphabet::Fraktur:
        switch (c.unicode()) {
        case u'C':
            return QStringLiteral("ℭ");
        case u'H':
            return QStringLiteral("ℌ");
        case u'I':
            return QStringLiteral("ℑ");
        case u'R':
            return QStringLiteral("ℜ");
        case u'Z':
            return QStringLiteral("ℨ");
        default:
            return shiftAscii(c, 0x1D504U, 0x1D51EU);
        }
    }
    return QString(c);
}

std::u16string_view asU16(QStringView v) {
    return std::u16string_view(reinterpret_cast<const char16_t*>(v.data()),
                               static_cast<std::size_t>(v.size()));
}

bool isAsciiAlpha(QChar c) {
    const ushort u = c.unicode();
    return (u >= u'A' && u <= u'Z') || (u >= u'a' && u <= u'z');
}

struct Token {
    enum class Kind { Cmd, Char, Open, Close, Sup, Sub, Amp };
    Kind kind = Kind::Char;
    QString text;
};

class Parser {
public:
    explicit Parser(QStringView text, int depth = 0) : m_chars(text), m_depth(depth) {}

    ParseResult run() {
        std::vector<Node> nodes = parseRow();
        while (!m_overflow) {
            const auto tk = peek();
            if (!tk || tk->kind != Token::Kind::Close) break;
            next();
            auto more = parseRow();
            for (auto& n : more)
                nodes.emplace_back(std::move(n));
        }
        if (m_overflow) return {Node(RowNode{}), true};
        if (!peek().has_value()) return {Node(RowNode{std::move(nodes)}), false};
        // Plusieurs lignes (`\\`) ou des colonnes (`&`) hors environnement : alignées comme `aligned`.
        m_i = 0;
        Node envNode = parseEnvironment(u"aligned");
        return {std::move(envNode), m_overflow};
    }

private:
    struct DepthGuard {
        Parser& p;
        explicit DepthGuard(Parser& parser) : p(parser) {
            if (++p.m_depth > MAX_PARSE_DEPTH) p.m_overflow = true;
        }
        ~DepthGuard() { --p.m_depth; }
    };

    void skipSpaces() {
        while (m_i < m_chars.size() && m_chars[m_i].isSpace())
            ++m_i;
    }

    std::optional<Token> next() {
        skipSpaces();
        if (m_i >= m_chars.size()) return std::nullopt;
        const QChar c = m_chars[m_i++];
        if (c == u'\\') {
            if (m_i >= m_chars.size()) return Token{Token::Kind::Char, QStringLiteral("\\")};
            if (isAsciiAlpha(m_chars[m_i])) {
                const qsizetype start = m_i;
                while (m_i < m_chars.size() && isAsciiAlpha(m_chars[m_i]))
                    ++m_i;
                QString name = m_chars.sliced(start, m_i - start).toString();
                if (m_i < m_chars.size() && m_chars[m_i] == u'*' && name == u"operatorname") {
                    name += u'*';
                    ++m_i;
                }
                return Token{Token::Kind::Cmd, std::move(name)};
            }
            return Token{Token::Kind::Cmd, takeCodePoint(m_chars[m_i++])};
        }
        switch (c.unicode()) {
        case u'{':
            return Token{Token::Kind::Open, {}};
        case u'}':
            return Token{Token::Kind::Close, {}};
        case u'^':
            return Token{Token::Kind::Sup, {}};
        case u'_':
            return Token{Token::Kind::Sub, {}};
        case u'&':
            return Token{Token::Kind::Amp, {}};
        default:
            return Token{Token::Kind::Char, takeCodePoint(c)};
        }
    }

    // Comme le Python, on avance d'un point de code : une paire de substitution (𝔼, 𝒪, emoji) reste entière.
    QString takeCodePoint(QChar c) {
        if (c.isHighSurrogate() && m_i < m_chars.size() && m_chars[m_i].isLowSurrogate()) {
            const QChar low = m_chars[m_i++];
            const std::array<QChar, 2> pair{c, low};
            return QString(pair.data(), 2);
        }
        return QString(c);
    }

    std::optional<Token> peek() {
        const qsizetype saved = m_i;
        auto tk = next();
        m_i = saved;
        return tk;
    }

    QString rawGroup() {
        skipSpaces();
        if (m_i >= m_chars.size() || m_chars[m_i] != u'{') return {};
        ++m_i;
        int depth = 1;
        QString out;
        while (m_i < m_chars.size()) {
            const QChar c = m_chars[m_i++];
            if (c == u'\\' && m_i < m_chars.size()) {
                const QChar esc = m_chars[m_i];
                if (esc == u'{' || esc == u'}' || esc == u'$' || esc == u'%' || esc == u'&' || esc == u'_' ||
                    esc == u'#') {
                    out += esc;
                    ++m_i;
                    continue;
                }
            }
            if (c == u'{') {
                ++depth;
            } else if (c == u'}') {
                --depth;
                if (depth == 0) break;
            }
            out += c;
        }
        return out;
    }

    std::optional<QString> optionalArgument() {
        skipSpaces();
        if (m_i >= m_chars.size() || m_chars[m_i] != u'[') return std::nullopt;
        ++m_i;
        const qsizetype start = m_i;
        while (m_i < m_chars.size() && m_chars[m_i] != u']')
            ++m_i;
        QString out = m_chars.sliced(start, m_i - start).toString();
        if (m_i < m_chars.size()) ++m_i;
        return out;
    }

    static bool stops(const Token& token) {
        if (token.kind == Token::Kind::Close || token.kind == Token::Kind::Amp) return true;
        if (token.kind == Token::Kind::Cmd)
            return token.text == u"\\" || token.text == u"right" || token.text == u"end";
        return false;
    }

    std::vector<Node> parseRow() {
        DepthGuard guard(*this);
        if (m_overflow) return {};
        std::vector<Node> nodes;
        while (!m_overflow) {
            const auto token = peek();
            if (!token || stops(*token)) break;
            next();
            if (token->kind == Token::Kind::Sup || token->kind == Token::Kind::Sub) {
                Node arg = parseArgument();
                Node base = nodes.empty() ? Node(AtomNode{QString(), AtomClass::Ord}) : [&] {
                    Node b = std::move(nodes.back());
                    nodes.pop_back();
                    return b;
                }();
                if (auto* scripts = std::get_if<ScriptsNode>(&base.value)) {
                    if (token->kind == Token::Kind::Sup)
                        scripts->sup = std::make_unique<Node>(std::move(arg));
                    else
                        scripts->sub = std::make_unique<Node>(std::move(arg));
                    nodes.emplace_back(std::move(base));
                } else {
                    ScriptsNode sc;
                    sc.base = std::make_unique<Node>(std::move(base));
                    if (token->kind == Token::Kind::Sup)
                        sc.sup = std::make_unique<Node>(std::move(arg));
                    else
                        sc.sub = std::make_unique<Node>(std::move(arg));
                    nodes.emplace_back(std::move(sc));
                }
            } else {
                if (auto node = parseAtom(*token)) nodes.emplace_back(std::move(*node));
            }
        }
        return nodes;
    }

    Node parseArgument() {
        DepthGuard guard(*this);
        if (m_overflow) return Node(RowNode{});
        const auto token = next();
        if (!token) return Node(RowNode{});
        if (auto node = parseAtom(*token)) return std::move(*node);
        return Node(RowNode{});
    }

    Node parseGroup() {
        DepthGuard guard(*this);
        if (m_overflow) return Node(RowNode{});
        std::vector<Node> nodes = parseRow();
        if (const auto tk = peek(); tk && tk->kind == Token::Kind::Close) next();
        if (nodes.size() == 1) return std::move(nodes[0]);
        return Node(RowNode{std::move(nodes)});
    }

    Node parseStyled(Alphabet alpha) {
        const Alphabet saved = m_alphabet;
        m_alphabet = alpha;
        Node node = parseArgument();
        m_alphabet = saved;
        return node;
    }

    std::optional<Node> parseAtom(const Token& token) {
        if (m_overflow) return std::nullopt;
        if (token.kind == Token::Kind::Open) return parseGroup();
        if (token.kind == Token::Kind::Close || token.kind == Token::Kind::Amp ||
            token.kind == Token::Kind::Sup || token.kind == Token::Kind::Sub)
            return std::nullopt;
        if (token.kind == Token::Kind::Char) {
            if (token.text.size() > 1) return Node(AtomNode{token.text, AtomClass::Ord});
            return parseCharacter(token.text[0]);
        }
        return parseCommand(token.text);
    }

    Node parseCharacter(QChar c) {
        if (c.isLetter()) return Node(AtomNode{styleLetter(c, m_alphabet), AtomClass::Ord});
        if (c.isDigit()) {
            const QString s = (m_alphabet == Alphabet::Bold)
                                  ? shiftAscii(c, std::nullopt, std::nullopt, 0x1D7CEU)
                                  : QString(c);
            return Node(AtomNode{s, AtomClass::Ord});
        }
        switch (c.unicode()) {
        case u'+':
            return Node(AtomNode{QStringLiteral("+"), AtomClass::Bin});
        case u'-':
            return Node(AtomNode{QStringLiteral("−"), AtomClass::Bin});
        case u'*':
            return Node(AtomNode{QStringLiteral("∗"), AtomClass::Bin});
        case u'=':
        case u'<':
        case u'>':
        case u':':
            return Node(AtomNode{QString(c), AtomClass::Rel});
        case u',':
        case u';':
            return Node(AtomNode{QString(c), AtomClass::Punct});
        case u'(':
        case u'[':
            return Node(AtomNode{QString(c), AtomClass::Open});
        case u')':
        case u']':
        case u'!':
        case u'?':
            return Node(AtomNode{QString(c), AtomClass::Close});
        case u'\'':
            return Node(AtomNode{QStringLiteral("′"), AtomClass::Ord});
        case u'~':
            return Node(SpaceNode{0.33});
        default:
            return Node(AtomNode{QString(c), AtomClass::Ord});
        }
    }

    std::optional<Node> parseCommand(const QString& name) {
        DepthGuard guard(*this);
        if (m_overflow) return std::nullopt;
        const std::u16string_view key = asU16(name);

        if (const auto it = symbolTable().find(key); it != symbolTable().end())
            return Node(AtomNode{it->second.glyph.toString(), it->second.cls});
        if (const auto it = greekTable().find(key); it != greekTable().end()) {
            const QString g =
                (m_alphabet == Alphabet::Italic) ? italicGreek(it->second) : it->second.toString();
            return Node(AtomNode{g, AtomClass::Ord});
        }
        if (const auto it = bigOperatorTable().find(key); it != bigOperatorTable().end()) {
            const QStringView sym = it->second;
            return Node(OpNode{sym.toString(), true, !isIntegralSymbol(sym)});
        }
        if (isFunctionName(key)) return Node(OpNode{name, false, isLimitFunction(key)});
        if (const auto it = spaceTable().find(key); it != spaceTable().end())
            return Node(SpaceNode{it->second});

        if (name == u"frac" || name == u"dfrac" || name == u"tfrac" || name == u"cfrac") {
            Node num = parseArgument();
            Node den = parseArgument();
            return Node(FracNode{std::make_unique<Node>(std::move(num)),
                                 std::make_unique<Node>(std::move(den)), true});
        }
        if (name == u"binom" || name == u"dbinom" || name == u"tbinom") {
            Node top = parseArgument();
            Node bot = parseArgument();
            auto frac = std::make_unique<Node>(FracNode{std::make_unique<Node>(std::move(top)),
                                                        std::make_unique<Node>(std::move(bot)), false});
            return Node(FencedNode{QStringLiteral("("), std::move(frac), QStringLiteral(")")});
        }
        if (name == u"sqrt") {
            NodePtr idxNode;
            if (const auto opt = optionalArgument()) {
                Parser sub(*opt, m_depth + 1);
                ParseResult res = sub.run();
                if (res.overflow) m_overflow = true;
                idxNode = std::make_unique<Node>(std::move(res.root));
            }
            Node rad = parseArgument();
            return Node(RootNode{std::make_unique<Node>(std::move(rad)), std::move(idxNode)});
        }
        if (name == u"left") {
            QString opening = parseDelimiter();
            std::vector<Node> inner = parseRow();
            if (const auto tk = peek(); tk && tk->kind == Token::Kind::Cmd && tk->text == u"right") next();
            QString closing = parseDelimiter();
            return Node(FencedNode{std::move(opening), std::make_unique<Node>(RowNode{std::move(inner)}),
                                   std::move(closing)});
        }
        if (name == u"right") return std::nullopt;
        if (name == u"middle" || name == u"big" || name == u"Big" || name == u"bigg" || name == u"Bigg" ||
            name == u"bigl" || name == u"bigr" || name == u"Bigl" || name == u"Bigr" || name == u"biggl" ||
            name == u"biggr") {
            QString d = parseDelimiter();
            const AtomClass cls = name.endsWith(u'l')   ? AtomClass::Open
                                  : name.endsWith(u'r') ? AtomClass::Close
                                                        : AtomClass::Ord;
            return Node(AtomNode{std::move(d), cls});
        }
        if (name == u"begin") return parseEnvironment(rawGroup());
        if (name == u"text" || name == u"textrm" || name == u"textup" || name == u"mbox" || name == u"hbox" ||
            name == u"textnormal" || name == u"textit" || name == u"textbf" || name == u"textsf" ||
            name == u"texttt")
            return Node(TextNode{rawGroup()});
        if (name == u"operatorname") return Node(OpNode{rawGroup(), false, false});
        if (name == u"operatorname*") return Node(OpNode{rawGroup(), false, true});

        if (name == u"mathrm" || name == u"rm" || name == u"mathup") return parseStyled(Alphabet::Roman);
        if (name == u"mathit") return parseStyled(Alphabet::Italic);
        if (name == u"mathbf" || name == u"bf" || name == u"bold") return parseStyled(Alphabet::Bold);
        if (name == u"boldsymbol" || name == u"bm") return parseStyled(Alphabet::BoldItalic);
        if (name == u"mathbb" || name == u"Bbb") return parseStyled(Alphabet::Blackboard);
        if (name == u"mathcal" || name == u"mathscr") return parseStyled(Alphabet::Script);
        if (name == u"mathfrak") return parseStyled(Alphabet::Fraktur);
        if (name == u"mathsf") return parseStyled(Alphabet::Sans);

        if (name == u"hat" || name == u"widehat" || name == u"bar" || name == u"overline" || name == u"vec" ||
            name == u"overrightarrow" || name == u"tilde" || name == u"widetilde" || name == u"dot" ||
            name == u"ddot" || name == u"underline" || name == u"check" || name == u"breve" ||
            name == u"acute" || name == u"grave") {
            Node base = parseArgument();
            return Node(AccentNode{std::make_unique<Node>(std::move(base)), name});
        }
        if (name == u"not") {
            const auto token = next();
            auto node = token ? parseAtom(*token) : std::nullopt;
            if (!node) return Node(AtomNode{QStringLiteral("/"), AtomClass::Ord});
            if (auto* atom = std::get_if<AtomNode>(&node->value)) {
                atom->text += u'\u0338';
                return node;
            }
            return node;
        }
        if (name == u"color" || name == u"label" || name == u"tag") {
            rawGroup();
            return std::nullopt;
        }
        if (name == u"textcolor" || name == u"colorbox") {
            rawGroup();
            return parseArgument();
        }
        if (name == u"displaystyle" || name == u"textstyle" || name == u"scriptstyle" || name == u"limits" ||
            name == u"nolimits" || name == u"nonumber" || name == u"notag")
            return std::nullopt;
        if (name == u"overbrace" || name == u"underbrace" || name == u"boxed" || name == u"phantom" ||
            name == u"mathop" || name == u"mathrel" || name == u"mathbin" || name == u"mathord")
            return parseArgument();
        if (name == u"{" || name == u"}" || name == u"%" || name == u"$" || name == u"#" || name == u"&" ||
            name == u"_") {
            const AtomClass cls = (name == u"{")   ? AtomClass::Open
                                  : (name == u"}") ? AtomClass::Close
                                                   : AtomClass::Ord;
            return Node(AtomNode{name, cls});
        }
        if (name == u"|") return Node(AtomNode{QStringLiteral("‖"), AtomClass::Ord});
        if (name == u"\\") return std::nullopt;
        return Node(TextNode{QStringLiteral("\\") + name});
    }

    QString parseDelimiter() {
        const auto token = next();
        if (!token) return {};
        if (token->kind == Token::Kind::Char) {
            if (token->text == u".") return {};
            if (token->text == u"<") return QStringLiteral("⟨");
            if (token->text == u">") return QStringLiteral("⟩");
            return token->text;
        }
        if (token->kind == Token::Kind::Cmd) {
            if (const auto it = delimiterTable().find(asU16(token->text)); it != delimiterTable().end())
                return it->second.toString();
        }
        return {};
    }

    Node parseEnvironment(QStringView name) {
        DepthGuard guard(*this);
        if (m_overflow) return Node(RowNode{});
        QString env = name.toString();
        env.remove(u'*');

        std::vector<CellAlign> columns;
        bool hasExplicitColumns = false;
        if (env == u"array") {
            const QString spec = rawGroup();
            hasExplicitColumns = true;
            for (const QChar c : spec) {
                if (c == u'l')
                    columns.emplace_back(CellAlign::Left);
                else if (c == u'c')
                    columns.emplace_back(CellAlign::Center);
                else if (c == u'r')
                    columns.emplace_back(CellAlign::Right);
            }
        } else if (env == u"alignat") {
            rawGroup();
        }

        std::vector<std::vector<Node>> rows;
        rows.emplace_back();
        while (!m_overflow) {
            std::vector<Node> cell = parseRow();
            if (cell.size() == 1)
                rows.back().emplace_back(std::move(cell[0]));
            else
                rows.back().emplace_back(RowNode{std::move(cell)});
            const auto token = next();
            if (!token) break;
            if (token->kind == Token::Kind::Amp) continue;
            if (token->kind == Token::Kind::Cmd && token->text == u"\\") {
                optionalArgument();
                rows.emplace_back();
            } else if (token->kind == Token::Kind::Cmd && token->text == u"end") {
                rawGroup();
                break;
            } else {
                break;
            }
        }

        // `\\` final : pas de ligne vide en bas.
        if (rows.size() > 1 && rows.back().size() == 1) {
            if (const auto* r = std::get_if<RowNode>(&rows.back()[0].value); r && r->nodes.empty())
                rows.pop_back();
        }

        std::size_t count = 1;
        for (const auto& r : rows)
            count = std::max(count, r.size());

        if (env == u"equation" || env == u"displaymath" || env == u"math") {
            if (!rows.empty() && !rows[0].empty()) return std::move(rows[0][0]);
            return Node(RowNode{});
        }
        if (env == u"aligned" || env == u"align" || env == u"alignat" || env == u"split" ||
            env == u"eqnarray" || env == u"flalign") {
            std::vector<CellAlign> align;
            if (count == 1) {
                align.emplace_back(CellAlign::Center);
            } else {
                align.reserve(count);
                for (std::size_t c = 0; c < count; ++c)
                    align.emplace_back((c % 2 == 0) ? CellAlign::Right : CellAlign::Left);
            }
            return Node(TableNode{std::move(rows), std::move(align), {}, {}, 0.0});
        }
        if (env == u"gathered" || env == u"gather" || env == u"multline")
            return Node(TableNode{std::move(rows), {CellAlign::Center}, {}, {}, 0.0});
        if (env == u"cases" || env == u"dcases")
            return Node(
                TableNode{std::move(rows), {CellAlign::Left, CellAlign::Left}, QStringLiteral("{"), {}, 1.0});
        if (env == u"rcases")
            return Node(
                TableNode{std::move(rows), {CellAlign::Left, CellAlign::Left}, {}, QStringLiteral("}"), 1.0});

        auto [left, right] = matrixFences(env);
        if (!hasExplicitColumns || columns.empty()) columns = {CellAlign::Center};
        return Node(TableNode{std::move(rows), std::move(columns), std::move(left), std::move(right), 0.9});
    }

    QStringView m_chars;
    qsizetype m_i = 0;
    Alphabet m_alphabet = Alphabet::Italic;
    int m_depth = 0;
    bool m_overflow = false;
};

// MARK: - Rendu Unicode simple (`plain`)

char32_t asciiLetterFromMath(char32_t cp) {
    if (cp == U'ℎ') return U'h';
    if (cp >= 0x1D44EU && cp <= 0x1D467U) return U'a' + (cp - 0x1D44EU);
    if (cp >= 0x1D434U && cp <= 0x1D44DU) return U'A' + (cp - 0x1D434U);
    if (cp == U'−') return U'-';
    return cp;
}

const std::unordered_map<char32_t, char32_t>& superscriptMap() {
    static const std::unordered_map<char32_t, char32_t> MAP = {
        {U'0', U'⁰'}, {U'1', U'¹'}, {U'2', U'²'}, {U'3', U'³'}, {U'4', U'⁴'}, {U'5', U'⁵'}, {U'6', U'⁶'},
        {U'7', U'⁷'}, {U'8', U'⁸'}, {U'9', U'⁹'}, {U'+', U'⁺'}, {U'-', U'⁻'}, {U'=', U'⁼'}, {U'(', U'⁽'},
        {U')', U'⁾'}, {U'a', U'ᵃ'}, {U'b', U'ᵇ'}, {U'c', U'ᶜ'}, {U'd', U'ᵈ'}, {U'e', U'ᵉ'}, {U'f', U'ᶠ'},
        {U'g', U'ᵍ'}, {U'h', U'ʰ'}, {U'i', U'ⁱ'}, {U'j', U'ʲ'}, {U'k', U'ᵏ'}, {U'l', U'ˡ'}, {U'm', U'ᵐ'},
        {U'n', U'ⁿ'}, {U'o', U'ᵒ'}, {U'p', U'ᵖ'}, {U'r', U'ʳ'}, {U's', U'ˢ'}, {U't', U'ᵗ'}, {U'u', U'ᵘ'},
        {U'v', U'ᵛ'}, {U'w', U'ʷ'}, {U'x', U'ˣ'}, {U'y', U'ʸ'}, {U'z', U'ᶻ'}, {U'A', U'ᴬ'}, {U'B', U'ᴮ'},
        {U'D', U'ᴰ'}, {U'E', U'ᴱ'}, {U'G', U'ᴳ'}, {U'H', U'ᴴ'}, {U'I', U'ᴵ'}, {U'J', U'ᴶ'}, {U'K', U'ᴷ'},
        {U'L', U'ᴸ'}, {U'M', U'ᴹ'}, {U'N', U'ᴺ'}, {U'O', U'ᴼ'}, {U'P', U'ᴾ'}, {U'R', U'ᴿ'}, {U'T', U'ᵀ'},
        {U'U', U'ᵁ'}, {U'V', U'ⱽ'}, {U'W', U'ᵂ'}, {U'′', U'′'},
    };
    return MAP;
}

const std::unordered_map<char32_t, char32_t>& subscriptMap() {
    static const std::unordered_map<char32_t, char32_t> MAP = {
        {U'0', U'₀'}, {U'1', U'₁'}, {U'2', U'₂'}, {U'3', U'₃'}, {U'4', U'₄'}, {U'5', U'₅'}, {U'6', U'₆'},
        {U'7', U'₇'}, {U'8', U'₈'}, {U'9', U'₉'}, {U'+', U'₊'}, {U'-', U'₋'}, {U'=', U'₌'}, {U'(', U'₍'},
        {U')', U'₎'}, {U'a', U'ₐ'}, {U'e', U'ₑ'}, {U'h', U'ₕ'}, {U'i', U'ᵢ'}, {U'j', U'ⱼ'}, {U'k', U'ₖ'},
        {U'l', U'ₗ'}, {U'm', U'ₘ'}, {U'n', U'ₙ'}, {U'o', U'ₒ'}, {U'p', U'ₚ'}, {U'r', U'ᵣ'}, {U's', U'ₛ'},
        {U't', U'ₜ'}, {U'u', U'ᵤ'}, {U'v', U'ᵥ'}, {U'x', U'ₓ'},
    };
    return MAP;
}

std::optional<QString> mapScript(const QString& text, const std::unordered_map<char32_t, char32_t>& table) {
    QString out;
    const auto cps = text.toUcs4();
    for (const uint rawCp : cps) {
        const auto cp = static_cast<char32_t>(rawCp);
        if (cp == U' ' || cp == U'\u2009') continue;
        const char32_t key = asciiLetterFromMath(cp);
        const auto it = table.find(key);
        if (it == table.end()) return std::nullopt;
        out += fromCodePoint(it->second);
    }
    return out;
}

bool isBinAfter(AtomClass cls) {
    return cls == AtomClass::Bin || cls == AtomClass::Op || cls == AtomClass::Rel || cls == AtomClass::Open ||
           cls == AtomClass::Punct;
}

std::optional<QString> plainNode(const Node& node) {
    return std::visit(
        [](const auto& n) -> std::optional<QString> {
            using T = std::decay_t<decltype(n)>;
            if constexpr (std::is_same_v<T, AtomNode> || std::is_same_v<T, TextNode>) {
                return n.text;
            } else if constexpr (std::is_same_v<T, SpaceNode>) {
                if (n.em >= 0.9) return QStringLiteral("  ");
                if (n.em > 0.2) return QStringLiteral(" ");
                if (n.em > 0.0) return QStringLiteral("\u2009");
                return QString();
            } else if constexpr (std::is_same_v<T, RowNode>) {
                QString out;
                AtomClass previous = AtomClass::None;
                for (const Node& child : n.nodes) {
                    const auto part = plainNode(child);
                    if (!part) return std::nullopt;
                    AtomClass cls = nodeClass(child);
                    if (cls == AtomClass::Bin && (previous == AtomClass::None || isBinAfter(previous)))
                        cls = AtomClass::Ord;
                    if (cls == AtomClass::Bin || cls == AtomClass::Rel) {
                        out += u' ' + *part + u' ';
                    } else if (cls == AtomClass::Punct) {
                        out += *part + u' ';
                    } else if (cls == AtomClass::Op) {
                        if (!out.isEmpty() && !out.endsWith(u' ')) out += u' ';
                        out += *part + u'\u2009';
                    } else {
                        out += *part;
                    }
                    if (cls != AtomClass::None) previous = cls;
                }
                return out.trimmed();
            } else if constexpr (std::is_same_v<T, ScriptsNode>) {
                if (!n.base) return std::nullopt;
                if (const auto* op = std::get_if<OpNode>(&n.base->value); op && op->limits)
                    return std::nullopt;
                const auto body = plainNode(*n.base);
                if (!body) return std::nullopt;
                QString out = *body;
                if (n.sub) {
                    const auto subText = plainNode(*n.sub);
                    if (!subText) return std::nullopt;
                    const auto mapped = mapScript(*subText, subscriptMap());
                    if (!mapped) return std::nullopt;
                    out += *mapped;
                }
                if (n.sup) {
                    const auto supText = plainNode(*n.sup);
                    if (!supText) return std::nullopt;
                    const auto mapped = mapScript(*supText, superscriptMap());
                    if (!mapped) return std::nullopt;
                    out += *mapped;
                }
                return out;
            } else if constexpr (std::is_same_v<T, OpNode>) {
                return n.name;
            } else if constexpr (std::is_same_v<T, RootNode>) {
                if (n.index || !n.radicand) return std::nullopt;
                const auto* atom = std::get_if<AtomNode>(&n.radicand->value);
                if (!atom) return std::nullopt;
                return QStringLiteral("√") + atom->text;
            } else if constexpr (std::is_same_v<T, FencedNode>) {
                if (!n.inner) return std::nullopt;
                const auto body = plainNode(*n.inner);
                if (!body) return std::nullopt;
                return n.left + *body + n.right;
            } else if constexpr (std::is_same_v<T, AccentNode>) {
                if (!n.base) return std::nullopt;
                const auto* atom = std::get_if<AtomNode>(&n.base->value);
                if (!atom || codePointCount(atom->text) != 1) return std::nullopt;
                QChar mark;
                if (n.kind == u"bar")
                    mark = u'\u0304';
                else if (n.kind == u"overline")
                    mark = u'\u0305';
                else if (n.kind == u"hat")
                    mark = u'\u0302';
                else if (n.kind == u"vec")
                    mark = u'\u20D7';
                else if (n.kind == u"tilde")
                    mark = u'\u0303';
                else if (n.kind == u"dot")
                    mark = u'\u0307';
                else if (n.kind == u"ddot")
                    mark = u'\u0308';
                else if (n.kind == u"check")
                    mark = u'\u030C';
                else
                    return std::nullopt;
                return atom->text + mark;
            } else {
                return std::nullopt;
            }
        },
        node.value);
}

} // namespace

Node::Node() : value(RowNode{}) {}

AtomClass nodeClass(const Node& node) {
    return std::visit(
        [](const auto& n) -> AtomClass {
            using T = std::decay_t<decltype(n)>;
            if constexpr (std::is_same_v<T, AtomNode>)
                return n.cls;
            else if constexpr (std::is_same_v<T, SpaceNode>)
                return AtomClass::None;
            else if constexpr (std::is_same_v<T, OpNode>)
                return AtomClass::Op;
            else if constexpr (std::is_same_v<T, ScriptsNode>) {
                const AtomClass inner = n.base ? nodeClass(*n.base) : AtomClass::None;
                return inner == AtomClass::None ? AtomClass::Ord : inner;
            } else
                return AtomClass::Ord;
        },
        node.value);
}

bool isIntegralSymbol(QStringView symbol) {
    return symbol == u"∫" || symbol == u"∬" || symbol == u"∭" || symbol == u"∮";
}

ParseResult parse(QStringView latex) {
    Parser parser(latex);
    return parser.run();
}

std::optional<QString> plain(QStringView latex) {
    const ParseResult res = parse(latex);
    if (res.overflow) return std::nullopt;
    return plainNode(res.root);
}

} // namespace hello::latex
