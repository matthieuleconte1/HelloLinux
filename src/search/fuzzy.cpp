#include "search/fuzzy.hpp"

#include <algorithm>
#include <ranges>
#include <vector>

namespace hello::fuzzy {

namespace {

constexpr bool isWordSeparator(QChar c) {
    return c == u' ' || c == u'-' || c == u'_' || c == u'.';
}

std::vector<QStringView> splitWords(QStringView text) {
    std::vector<QStringView> words;
    qsizetype i = 0;
    const qsizetype n = text.size();
    while (i < n) {
        while (i < n && isWordSeparator(text[i]))
            ++i;
        const qsizetype start = i;
        while (i < n && !isWordSeparator(text[i]))
            ++i;
        if (i > start) words.emplace_back(text.sliced(start, i - start));
    }
    return words;
}

QString fullCaseFold(QStringView s) {
    // QString::toCaseFolded() ne fait que le repli 1-pour-1 ; on gère en plus ß/ẞ → ss comme str.casefold().
    QString expanded;
    expanded.reserve(s.size());
    for (const QChar c : s) {
        if (c == QChar(0x00DF) || c == QChar(0x1E9E))
            expanded += QStringLiteral("ss");
        else
            expanded += c;
    }
    return expanded.toCaseFolded();
}

} // namespace

QString fold(QStringView s) {
    const QString decomposed = fullCaseFold(s).normalized(QString::NormalizationForm_D);
    QString out;
    out.reserve(decomposed.size());
    for (const QChar c : decomposed) {
        if (c.combiningClass() == 0) out += c;
    }
    return out;
}

std::optional<int> score(QStringView query, QStringView target) {
    if (query.isEmpty()) return 0;
    if (target == query) return 1000;
    if (target.startsWith(query)) return 900 - std::min(static_cast<int>(target.size() - query.size()), 50);

    const std::vector<QStringView> words = splitWords(target);
    if (std::ranges::any_of(words, [query](QStringView w) { return w.startsWith(query); }))
        return 800 - std::min(static_cast<int>(target.size()), 50);

    if (query.size() >= 2) {
        QString initials;
        initials.reserve(static_cast<qsizetype>(words.size()));
        for (const QStringView w : words)
            initials += w.front();
        if (QStringView(initials).startsWith(query)) return 750;
    }

    if (target.contains(query)) return 600 - std::min(static_cast<int>(target.size()), 50);
    if (query.size() < 3) return std::nullopt;

    // Sous-séquence : « vsd » → « visual studio code »
    int result = 300;
    qsizetype index = 0;
    bool adjacent = false;
    for (const QChar ch : query) {
        const qsizetype found = target.indexOf(ch, index);
        if (found < 0) return std::nullopt;
        if (found == index && adjacent)
            result += 12;
        else
            result -= std::min(static_cast<int>(found - index), 10);
        adjacent = true;
        index = found + 1;
    }
    return std::max(result, 1);
}

bool wordsMatch(QStringView query, QStringView text) {
    std::vector<QStringView> textWords;
    qsizetype pos = 0;
    while (pos <= text.size()) {
        const qsizetype next = text.indexOf(u' ', pos);
        const qsizetype end = next < 0 ? text.size() : next;
        textWords.emplace_back(text.sliced(pos, end - pos));
        if (next < 0) break;
        pos = next + 1;
    }

    qsizetype qpos = 0;
    while (qpos < query.size()) {
        const qsizetype next = query.indexOf(u' ', qpos);
        const qsizetype end = next < 0 ? query.size() : next;
        const QStringView q = query.sliced(qpos, end - qpos);
        if (!q.isEmpty() && !std::ranges::any_of(textWords, [q](QStringView w) { return w.startsWith(q); }))
            return false;
        if (next < 0) break;
        qpos = next + 1;
    }
    return true;
}

} // namespace hello::fuzzy
