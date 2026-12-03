#include "search/launch_env.hpp"

#include <QFileInfo>
#include <QRegularExpression>
#include <vector>

namespace hello::launch_env {

namespace {

bool isLayerShellLib(const QString& path) {
    static const QRegularExpression RE(QStringLiteral(R"((^|/)libgtk4-layer-shell\.so(\.\d+)*$)"));
    return RE.match(path).hasMatch();
}

bool isHelloRoot(const QString& dir) {
    return QFileInfo(dir + QStringLiteral("/hello/__init__.py")).isFile() &&
           QFileInfo(dir + QStringLiteral("/bin/hello")).isFile();
}

struct RawToken {
    QString text;
    bool quoted = false;
};

std::vector<RawToken> tokenizeExec(const QString& exec) {
    std::vector<RawToken> tokens;
    QString current;
    bool inToken = false;
    bool quoted = false;
    bool inDouble = false;
    bool inSingle = false;

    const qsizetype n = exec.size();
    for (qsizetype i = 0; i < n; ++i) {
        const QChar c = exec[i];
        if (inSingle) {
            if (c == u'\'') {
                inSingle = false;
            } else {
                current += c;
            }
            continue;
        }
        if (inDouble) {
            if (c == u'"') {
                inDouble = false;
            } else if (c == u'\\' && i + 1 < n) {
                const QChar next = exec[i + 1];
                if (next == u'"' || next == u'\\' || next == u'$' || next == u'`') {
                    current += next;
                    ++i;
                } else {
                    current += c;
                }
            } else {
                current += c;
            }
            continue;
        }

        if (c == u' ' || c == u'\t') {
            if (inToken) {
                tokens.push_back({std::move(current), quoted});
                current.clear();
                inToken = false;
                quoted = false;
            }
        } else if (c == u'"') {
            inDouble = true;
            inToken = true;
            quoted = true;
        } else if (c == u'\'') {
            inSingle = true;
            inToken = true;
            quoted = true;
        } else if (c == u'\\' && i + 1 < n) {
            inToken = true;
            current += exec[++i];
        } else {
            inToken = true;
            current += c;
        }
    }
    if (inToken) tokens.push_back({std::move(current), quoted});
    return tokens;
}

bool isDeprecatedCode(QChar code) {
    return code == u'd' || code == u'D' || code == u'n' || code == u'N' || code == u'v' || code == u'm';
}

} // namespace

QProcessEnvironment cleaned(const QProcessEnvironment& env) {
    QProcessEnvironment out = env;

    if (out.contains(QStringLiteral("LD_PRELOAD"))) {
        static const QRegularExpression SEP(QStringLiteral("[: ]+"));
        const QStringList parts = out.value(QStringLiteral("LD_PRELOAD")).split(SEP, Qt::SkipEmptyParts);
        QStringList kept;
        for (const QString& p : parts) {
            if (!isLayerShellLib(p)) kept.append(p);
        }
        if (kept.isEmpty())
            out.remove(QStringLiteral("LD_PRELOAD"));
        else
            out.insert(QStringLiteral("LD_PRELOAD"), kept.join(u':'));
    }

    if (out.contains(QStringLiteral("PYTHONPATH"))) {
        const QStringList parts = out.value(QStringLiteral("PYTHONPATH")).split(u':', Qt::SkipEmptyParts);
        QStringList kept;
        for (const QString& p : parts) {
            if (!isHelloRoot(p)) kept.append(p);
        }
        if (kept.isEmpty())
            out.remove(QStringLiteral("PYTHONPATH"));
        else
            out.insert(QStringLiteral("PYTHONPATH"), kept.join(u':'));
    }

    return out;
}

QStringList expandExec(const QString& exec, const ExecContext& ctx) {
    const std::vector<RawToken> tokens = tokenizeExec(exec);
    QStringList out;
    out.reserve(static_cast<qsizetype>(tokens.size()));

    for (const RawToken& tok : tokens) {
        const QString& t = tok.text;
        if (t == QLatin1String("%F") || t == QLatin1String("%U")) {
            out.append(ctx.args);
            continue;
        }
        if (t == QLatin1String("%f") || t == QLatin1String("%u")) {
            if (!ctx.args.isEmpty()) out.append(ctx.args.first());
            continue;
        }
        if (t == QLatin1String("%i")) {
            if (!ctx.icon.isEmpty()) {
                out.append(QStringLiteral("--icon"));
                out.append(ctx.icon);
            }
            continue;
        }
        if (t == QLatin1String("%c")) {
            out.append(ctx.name);
            continue;
        }
        if (t == QLatin1String("%k")) {
            out.append(ctx.desktopPath);
            continue;
        }
        if (t.size() == 2 && t[0] == u'%' && isDeprecatedCode(t[1])) continue;

        QString expanded;
        expanded.reserve(t.size());
        bool hadFieldCode = false;
        for (qsizetype i = 0; i < t.size(); ++i) {
            if (t[i] == u'%' && i + 1 < t.size()) {
                const QChar code = t[i + 1];
                if (code == u'%') {
                    expanded += u'%';
                    ++i;
                    continue;
                }
                if (code == u'c') {
                    expanded += ctx.name;
                    hadFieldCode = true;
                    ++i;
                    continue;
                }
                if (code == u'k') {
                    expanded += ctx.desktopPath;
                    hadFieldCode = true;
                    ++i;
                    continue;
                }
                if (code == u'f' || code == u'u') {
                    if (!ctx.args.isEmpty()) expanded += ctx.args.first();
                    hadFieldCode = true;
                    ++i;
                    continue;
                }
                if (code == u'F' || code == u'U') {
                    expanded += ctx.args.join(u' ');
                    hadFieldCode = true;
                    ++i;
                    continue;
                }
                if (code == u'i' || isDeprecatedCode(code)) {
                    hadFieldCode = true;
                    ++i;
                    continue;
                }
            }
            expanded += t[i];
        }
        if (!expanded.isEmpty() || (tok.quoted && !hadFieldCode)) out.append(std::move(expanded));
    }

    return out;
}

} // namespace hello::launch_env
