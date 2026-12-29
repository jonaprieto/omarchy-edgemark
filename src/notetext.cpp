#include "notetext.h"

#include <QRegularExpression>
#include <QStringDecoder>
#include <QTextBoundaryFinder>
#include <QUuid>

#include "filerules.h"

namespace NoteText {
namespace {

bool isBlank(QChar c) {
    return c == ' ' || c == '\t' || c.category() == QChar::Separator_Space;
}

QString trimBlanks(const QString &s) {
    qsizetype from = 0, to = s.size();
    while (from < to && isBlank(s[from])) ++from;
    while (to > from && isBlank(s[to - 1])) --to;
    return s.mid(from, to - from);
}

QString trimAny(const QString &s, const QString &chars) {
    qsizetype from = 0, to = s.size();
    while (from < to && chars.contains(s[from])) ++from;
    while (to > from && chars.contains(s[to - 1])) --to;
    return s.mid(from, to - from);
}

qsizetype lineEnd(const QString &text, qsizetype from) {
    while (from < text.size() && newlineLength(text, from) == 0) ++from;
    return from;
}

bool isYamlKeyLine(const QString &line) {
    const qsizetype colon = line.indexOf(':');
    if (colon <= 0) return false;
    if (colon + 1 < line.size() && line[colon + 1] != ' ' && line[colon + 1] != '\t') return false;
    const QString key = line.left(colon);
    if (key[0] == '"' || key[0] == '\'') return key.size() >= 2 && key.back() == key[0];
    for (const QChar c : key)
        if (!c.isLetter() && !c.isNumber() && !c.isMark() && !c.isSurrogate() && c != '_' && c != '-' && c != '.')
            return false;
    return true;
}

bool isUuid(const QString &s) {
    static const QRegularExpression plain("^[0-9A-Fa-f]{8}(-[0-9A-Fa-f]{4}){3}-[0-9A-Fa-f]{12}\\z");
    return plain.match(s).hasMatch();
}

} // namespace

int newlineLength(const QString &text, qsizetype pos) {
    if (pos >= text.size()) return 0;
    const char16_t c = text[pos].unicode();
    if (c == '\r') return pos + 1 < text.size() && text[pos + 1] == '\n' ? 2 : 1;
    return (c >= 0x0a && c <= 0x0c) || c == 0x85 || c == 0x2028 || c == 0x2029 ? 1 : 0;
}

QString firstLine(const QString &text) {
    return text.left(lineEnd(text, 0));
}

std::optional<FrontMatter> frontMatter(const QString &text) {
    if (!text.startsWith("---")) return std::nullopt;
    FrontMatter result;
    bool first = true;
    for (qsizetype start = 0; start < text.size();) {
        const qsizetype end = lineEnd(text, start);
        const QString line = text.mid(start, end - start);
        const qsizetype next = end + newlineLength(text, end);
        if (first) {
            if (line != "---" || end >= text.size()) return std::nullopt;
            first = false;
        } else {
            const QString trimmed = trimBlanks(line);
            if (trimmed == "---") {
                result.body = text.mid(next + newlineLength(text, next));
                return result;
            }
            if (const qsizetype colon = trimmed.indexOf(':'); colon >= 0) {
                const QString key = trimBlanks(trimmed.left(colon));
                if (!key.isEmpty()) result.metadata.insert(key, trimBlanks(trimmed.mid(colon + 1)));
            } else if (!(trimmed.isEmpty() || line[0] == ' ' || line[0] == '\t' || line[0] == '#' || line.startsWith("- "))) {
                result.isYaml = false;
            }
        }
        start = next;
    }
    return std::nullopt;
}

std::optional<FrontMatter> legacyFrontMatter(const QString &text) {
    auto parsed = frontMatter(text);
    return parsed && isUuid(parsed->metadata.value("id")) ? parsed : std::nullopt;
}

QString strippingLegacyFrontMatter(const QString &text) {
    const auto parsed = legacyFrontMatter(text);
    return parsed ? parsed->body : text;
}

qsizetype frontMatterCloseLine(const QString &text) {
    if (!text.startsWith("---")) return -1;
    bool first = true, hasKey = false;
    for (qsizetype start = 0; start < text.size();) {
        const qsizetype end = lineEnd(text, start);
        const QString line = text.mid(start, end - start);
        QString trimmed = line;
        while (trimmed.endsWith(' ') || trimmed.endsWith('\t')) trimmed.chop(1);
        if (first) {
            if (trimmed != "---" || end >= text.size()) return -1;
            first = false;
        } else if (trimmed == "---" || trimmed == "...") {
            return hasKey ? start : -1;
        } else if (isYamlKeyLine(trimmed)) {
            hasKey = true;
        } else if (!(trimmed.isEmpty() || line[0] == ' ' || line[0] == '\t' || trimmed.startsWith('#')
                     || trimmed == "-" || trimmed.startsWith("- "))) {
            return -1;
        }
        start = end + newlineLength(text, end);
    }
    return -1;
}

QString title(const QString &content) {
    QString source = content;
    if (const auto block = frontMatter(content); block && block->isYaml) {
        const QString named = trimAny(block->metadata.value("title"), "\"'");
        if (!named.isEmpty()) return named;
        source = block->body;
    }
    const QString line = firstLine(source);
    qsizetype from = 0;
    while (from < line.size() && (line[from] == '#' || line[from] == ' ')) ++from;
    return from == line.size() ? QStringLiteral("Untitled") : line.mid(from);
}

QString withTitle(const QString &content, const QString &title) {
    qsizetype start = 0;
    if (const auto block = frontMatter(content); block && block->isYaml) {
        start = content.size() - block->body.size();
        if (!trimAny(block->metadata.value("title"), "\"'").isEmpty()) {
            static const QRegularExpression named("^[ \\t]*title[ \\t]*:[ \\t]*([\"']?)([^\\r\\n]*?)\\1[ \\t]*\\r?$", QRegularExpression::MultilineOption);
            QRegularExpressionMatch last;
            for (auto it = named.globalMatch(content.left(start)); it.hasNext();) last = it.next();
            if (last.hasMatch()) return content.left(last.capturedStart(2)) + title + content.mid(last.capturedEnd(2));
        }
    }
    const QString line = firstLine(content.mid(start));
    qsizetype from = 0;
    while (from < line.size() && line[from] == ' ') ++from;
    const qsizetype marks = from;
    while (from < line.size() && line[from] == '#') ++from;
    if (from > marks) return content.left(start) + line.mid(marks, from - marks) + " " + title + content.mid(start + line.size());
    const QString newline = content.contains("\r\n") ? "\r\n" : "\n";
    return content.left(start) + "# " + title + newline + newline + content.mid(start);
}

QString sanitizeForFilename(const QString &title, int maxBytes) {
    static const QRegularExpression hyphens("-{2,}");
    QString result = title.trimmed();
    if (result.isEmpty()) return QStringLiteral("Untitled");
    for (QChar &c : result)
        if (c == ' ' || c.isNull() || QStringLiteral("/\\:*?\"<>|").contains(c)) c = '-';
    result = trimAny(result.replace(hyphens, "-"), "-");
    while (result.startsWith('.') || result.startsWith('-')) result.remove(0, 1);

    QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, result);
    qsizetype cut = 0, bytes = 0;
    while (cut < result.size()) {
        const qsizetype next = finder.toNextBoundary();
        if (next < 0) break;
        bytes += QStringView(result).mid(cut, next - cut).toUtf8().size();
        if (bytes > maxBytes) break;
        cut = next;
    }
    result = trimAny(result.left(cut), "-");
    return result.isEmpty() ? QStringLiteral("Untitled") : result;
}

Heading splitHeading(const QString &content) {
    const QString heading = firstLine(content);
    if (!heading.startsWith('#')) return {{}, {}, content};
    qsizetype body = heading.size();
    while (const int length = newlineLength(content, body)) body += length;
    return {heading, content.mid(heading.size(), body - heading.size()), content.mid(body)};
}

QString joinHeading(const QString &heading, const QString &separator, const QString &body) {
    if (heading.isEmpty()) return body;
    return heading + (separator.isEmpty() && !body.isEmpty() ? QStringLiteral("\n\n") : separator) + body;
}

QString decodeLegacyEncoding(const QByteArray &data) {
    static const char16_t high[32] = {
        0x20ac, 0, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021, 0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017d, 0,
        0, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0, 0x017e, 0x0178};
    QString text = QString::fromLatin1(data);
    for (QChar &c : text) {
        const char16_t u = c.unicode();
        if (u < 0x80 || u > 0x9f) continue;
        if (!high[u - 0x80]) return QString::fromLatin1(data);
        c = QChar(high[u - 0x80]);
    }
    return text;
}

bool isWide(const QByteArray &data) {
    return data.startsWith("\xFF\xFE") || data.startsWith("\xFE\xFF");
}

QString decode(const QByteArray &data) {
    if (isWide(data)) {
        QStringDecoder decoder(QStringDecoder::Utf16);
        const QString text = decoder(data);
        if (!decoder.hasError()) return text;
    }
    if (const auto text = FileRules::decodeUtf8(data)) return text->startsWith(QChar(0xFEFF)) ? text->mid(1) : *text;
    return decodeLegacyEncoding(data);
}

QString safeAssetStem(const QString &stem) {
    QString safe = stem;
    for (QChar &c : safe)
        if (QStringLiteral("()[]{}<>`").contains(c)) c = '-';
    return safe;
}

QString safeAssetPath(const QString &path) {
    const qsizetype slash = path.indexOf('/');
    if (!path.startsWith('.') || slash < 0) return {};
    const QString stem = path.mid(1, slash - 1), safe = safeAssetStem(stem);
    return safe == stem ? QString() : "." + safe + path.mid(slash);
}

} // namespace NoteText
