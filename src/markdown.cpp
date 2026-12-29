// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#include "markdown.h"

#include <QFile>
#include <QFontMetricsF>
#include <QLoggingCategory>
#include <QRegularExpression>
#include <QTextDocument>
#include <cmath>

#include "notetext.h"

namespace {

enum State { Normal = 0, FrontMatter = 1, Math = 2, Fence = 16 };
constexpr int maxStyledLine = 5000, maxCode = 64 * 1024;

struct Opening {
    QChar mark;
    int length = 0;
    QString language;
};

Opening openingFence(const QString &line) {
    static const QRegularExpression pattern("^ {0,3}(`{3,}|~{3,})\\s*([^\\s`]*)([^`]*)$");
    const auto match = pattern.match(line);
    if (!match.hasMatch()) return {};
    return {match.captured(1)[0], int(match.capturedLength(1)), match.captured(2).toLower()};
}

bool closesFence(const QString &line, QChar mark, int length) {
    const QString text = line.trimmed();
    return text.size() >= length && text.count(mark) == text.size() && line.indexOf(mark) <= 3;
}

int fenceState(const Opening &fence) {
    return Fence + std::min(fence.length, 1000) * 2 + (fence.mark == '~');
}

bool opensMath(const QString &line) {
    const QString text = line.trimmed();
    if (!text.startsWith("$$")) return false;
    const qsizetype close = text.indexOf("$$", 2);
    return close < 0 || close == text.size() - 2;
}

bool isTableRule(const QString &line) {
    static const QRegularExpression pattern("^\\s*\\|?\\s*:?-+:?\\s*(\\|\\s*:?-+:?\\s*)*\\|?\\s*$");
    return line.contains('|') && pattern.match(line).hasMatch();
}

QString forQtEngine(QString script) {
    return script.remove("__proto__:null,").replace("\\p{XID_Continue}", "[\\w\\u00aa-\\uffff]").replace("\\p{XID_Start}", "A-Za-z\\u00aa-\\uffff").replace("\\p{L}", "A-Za-z\\u00aa-\\uffff");
}

QStringList cells(const QString &line) {
    QString text = line.trimmed();
    if (text.startsWith('|')) text.remove(0, 1);
    if (text.endsWith('|') && !text.endsWith("\\|")) text.chop(1);
    static const QRegularExpression bar("(?<!\\\\)\\|");
    QStringList list = text.split(bar);
    for (QString &cell : list) cell = cell.trimmed().replace("\\|", "|");
    return list;
}

const QRegularExpression &taskLine() {
    static const QRegularExpression pattern("^(\\s*[-*+] )(\\[[ xX]\\]) ");
    return pattern;
}

const QRegularExpression &linkPattern() {
    static const QRegularExpression pattern("(!?)\\[([^\\]\\n]*)\\]\\(([^)\\s]+)(?:\\s+\"[^\"]*\")?\\)|<?(https?://[^\\s<>)\\]]+)>?");
    return pattern;
}

const QRegularExpression &codePattern() {
    static const QRegularExpression pattern("(?<!`)(`+)(?!`)(.+?)(?<!`)\\1(?!`)");
    return pattern;
}

QList<std::pair<qsizetype, qsizetype>> ranges(const QRegularExpression &pattern, const QString &text) {
    QList<std::pair<qsizetype, qsizetype>> list;
    for (auto it = pattern.globalMatch(text); it.hasNext();) {
        const auto match = it.next();
        list << std::pair(match.capturedStart(), match.capturedEnd());
    }
    return list;
}

QList<std::pair<qsizetype, qsizetype>> inlineMath(const QString &text) {
    if (!text.contains('$') || text.size() > maxStyledLine) return {};
    static const QRegularExpression math("(?<![\\\\$\\w])\\$(?=\\S)([^$\\n]+?)(?<=\\S)\\$(?![\\d$])");
    const auto blocked = ranges(codePattern(), text) + ranges(linkPattern(), text);
    auto found = ranges(math, text);
    found.removeIf([&](const auto &one) {
        return std::any_of(blocked.begin(), blocked.end(), [&](const auto &other) { return one.first < other.second && other.first < one.second; });
    });
    return found;
}

} // namespace

void Markdown::setTarget(QQuickTextDocument *target) {
    if (m_target == target) return;
    m_target = target;
    attach(target ? target->textDocument() : nullptr);
    emit styleChanged();
}

void Markdown::attach(QTextDocument *document) {
    disconnect(m_changes);
    m_scanned = QString();
    setDocument(document);
    if (!document) return;
    m_changes = connect(document, &QTextDocument::contentsChanged, this, [this] {
        if (this->document()->toPlainText() == m_scanned) return;
        scan();
        if (m_grammar && m_language.isEmpty() && !m_plain) m_grammar->check(m_scanned);
    });
    if (m_grammar) m_grammar->clear();
    scan();
    rehighlight();
    if (m_grammar && m_language.isEmpty() && !m_plain) m_grammar->check(m_scanned);
}

void Markdown::setStyle(const QVariantMap &style) {
    if (m_style == style) return;
    m_style = style;
    rehighlight();
    emit styleChanged();
}

void Markdown::setLanguage(const QString &language) {
    if (m_language == language) return;
    m_language = language;
    if (document()) scan();
    rehighlight();
    emit styleChanged();
}

void Markdown::setPlain(bool plain) {
    if (m_plain == plain) return;
    m_plain = plain;
    if (document()) scan();
    rehighlight();
    emit styleChanged();
}

void Markdown::setSpelling(Spelling *spelling) {
    if (m_spelling == spelling) return;
    disconnect(m_words);
    m_spelling = spelling;
    if (spelling) m_words = connect(spelling, &Spelling::changed, this, &Markdown::rehighlight);
    rehighlight();
    emit styleChanged();
}

void Markdown::setGrammar(Grammar *grammar) {
    if (m_grammar == grammar) return;
    disconnect(m_lints);
    if (m_grammar) m_grammar->clear();
    m_grammar = grammar;
    if (grammar) {
        m_lints = connect(grammar, &Grammar::changed, this, &Markdown::rehighlight);
        if (m_language.isEmpty() && !m_plain) grammar->check(m_scanned);
    }
    rehighlight();
    emit styleChanged();
}

void Markdown::setInlineSize(const QString &key, int width, int height) {
    const QSize size(width, height);
    if (size.isEmpty() || m_inline.value(key) == size) return;
    m_inline[key] = size;
    if (!document()) return;
    scan();
    for (const QVariant &one : QVariantList(m_decorations))
        if (one.toMap().value("key") == key) rehighlightBlock(document()->findBlock(one.toMap().value("start").toInt()));
}

bool Markdown::isProse(int position) const {
    if (!document() || m_plain || !m_language.isEmpty()) return false;
    const QTextBlock block = document()->findBlock(position);
    if (block.userState() != Normal || m_folds.contains(block.blockNumber())) return false;
    const QString text = block.text();
    const int column = position - block.position();
    for (const auto &[from, to] : ranges(codePattern(), text) + ranges(linkPattern(), text) + inlineMath(text))
        if (column >= from && column <= to) return false;
    return text.left(column).count('`') % 2 == 0;
}

QVariantList Markdown::wordAt(int position) const {
    if (!document()) return {position, position};
    const QTextBlock block = document()->findBlock(position);
    const QString text = block.text();
    const auto letter = [&](int at) { return text[at].isLetter() || text[at].isMark() || text[at] == '\'' || text[at] == QChar(0x2019); };
    int start = position - block.position(), end = start;
    while (start > 0 && letter(start - 1)) --start;
    while (end < text.size() && letter(end)) ++end;
    return {block.position() + start, block.position() + end};
}

QVariantMap Markdown::issueAt(int position) const {
    if (!document() || !m_grammar || !isProse(position)) return {};
    const QTextBlock block = document()->findBlock(position);
    for (const Grammar::Issue &issue : m_grammar->issues(block.text())) {
        const int start = block.position() + issue.start;
        if (position >= start && position <= start + issue.length)
            return {{"start", start}, {"end", start + issue.length}, {"message", issue.message}, {"replacements", issue.replacements}};
    }
    return {};
}

void Markdown::setCursor(int position) {
    if (m_cursor == position) return;
    m_cursor = position;
    emit cursorChanged();
    if (!document()) return;
    const int block = position < 0 ? -1 : document()->findBlock(position).blockNumber();
    if (block == m_cursorBlock) return;
    const int before = std::exchange(m_cursorBlock, block);
    scan();
    for (const int number : {before, block})
        if (const QTextBlock line = document()->findBlockByNumber(number); number >= 0 && line.isValid()) rehighlightBlock(line);
}

void Markdown::setBlockHeight(const QString &key, int height) {
    if (height <= 0 || m_heights.value(key) == height) return;
    m_heights[key] = height;
    if (document()) scan();
}

void Markdown::scan() {
    m_scanned = document()->toPlainText();
    QHash<int, Fold> folds;
    QHash<int, QList<Span>> code;
    QVariantList decorations;
    const QStringList lines = m_scanned.split('\n');
    QList<int> starts;
    int offset = 0;
    for (const QString &line : lines) {
        starts << offset;
        offset += line.size() + 1;
    }
    auto place = [&](const QString &type, int first, int last, const QString &source, QVariantMap more = {}) {
        const QString key = type + ":" + source;
        const bool editing = m_cursorBlock >= first && m_cursorBlock <= last;
        const int height = m_heights.value(key);
        more.insert({{"type", type}, {"key", key}, {"source", source}, {"start", starts[first]}, {"end", int(starts[last] + lines[last].size())},
                     {"editing", editing}, {"ready", height > 0 && !editing}});
        decorations << more;
        if (editing || height == 0) return;
        for (int i = first; i <= last; ++i) folds[i] = {i == first ? height : 0, i == first};
    };
    auto colour = [&](const QStringList &body, int first, const QString &language) {
        const auto spans = highlightCode(body.join('\n'), language);
        for (int i = 0; i < spans.size(); ++i)
            if (!spans[i].isEmpty()) code[first + i] = spans[i];
    };
    if (!m_language.isEmpty()) {
        if (!m_plain) colour(lines, 0, m_language);
    } else if (!m_plain) {
        int i = 0;
        if (lines.value(0).trimmed() == "---")
            for (int end = 1; end < lines.size(); ++end)
                if (lines[end].trimmed() == "---") {
                    i = end + 1;
                    break;
                }
        while (i < lines.size()) {
            const QString &line = lines[i];
            const QString trimmed = line.trimmed();
            if (const Opening fence = openingFence(line); fence.length) {
                int end = i + 1;
                while (end < lines.size() && !closesFence(lines[end], fence.mark, fence.length)) ++end;
                const QStringList body = lines.mid(i + 1, end - i - 1);
                const bool closed = end < lines.size();
                if (closed && fence.language == "mermaid" && !body.join("").trimmed().isEmpty()) {
                    place("mermaid", i, end, body.join('\n'));
                } else {
                    colour(body, i + 1, fence.language);
                    decorations << QVariantMap{{"type", "code"}, {"key", "code"}, {"source", body.join('\n')}, {"language", fence.language},
                                               {"start", starts[i]}, {"end", int(starts[std::min<int>(end, lines.size() - 1)])}, {"lines", body.size()}};
                }
                i = end + 1;
                continue;
            }
            if (opensMath(line)) {
                int end = i;
                if (trimmed.size() < 5 || !trimmed.endsWith("$$"))
                    for (end = i + 1; end < lines.size() && !lines[end].trimmed().endsWith("$$"); ++end) {}
                if (end < lines.size()) {
                    QString source = lines.mid(i, end - i + 1).join('\n').trimmed();
                    source = source.mid(2, source.size() - 4).trimmed();
                    if (!source.isEmpty()) place("math", i, end, source);
                    i = end + 1;
                    continue;
                }
            }
            if (line.contains('|') && i + 1 < lines.size() && isTableRule(lines[i + 1]) && cells(line).size() == cells(lines[i + 1]).size()) {
                int end = i + 1;
                while (end + 1 < lines.size() && lines[end + 1].contains('|') && !lines[end + 1].trimmed().isEmpty()) ++end;
                const qsizetype columns = cells(line).size();
                QStringList align;
                for (const QString &rule : cells(lines[i + 1]))
                    align << (rule.endsWith(':') ? rule.startsWith(':') ? "center" : "right" : "left");
                QVariantList rows;
                for (int row = i; row <= end; ++row) {
                    if (row == i + 1) continue;
                    QStringList list = cells(lines[row]).mid(0, columns);
                    while (list.size() < columns) list << QString();
                    rows << QVariant(list);
                }
                place("table", i, end, lines.mid(i, end - i + 1).join('\n'), {{"rows", rows}, {"align", align}});
                i = end + 1;
                continue;
            }
            static const QRegularExpression image("^\\s*!\\[([^\\]]*)\\]\\(<?([^)>]+?)>?\\)\\s*$");
            if (const auto match = image.match(line); match.hasMatch()) place("image", i, i, match.captured(2), {{"alt", match.captured(1)}});
            else if (const auto task = taskLine().match(line); task.hasMatch())
                decorations << QVariantMap{{"type", "task"}, {"key", "task"}, {"start", int(starts[i] + task.capturedStart(2))}, {"end", int(starts[i] + task.capturedEnd(2))},
                                           {"done", task.captured(2) != "[ ]"}, {"editing", m_cursorBlock == i}};
            for (const auto &[from, to] : inlineMath(line)) {
                const QString source = line.mid(from + 1, to - from - 2), key = "inline:" + source;
                decorations << QVariantMap{{"type", "inline"}, {"key", key}, {"source", source}, {"start", int(starts[i] + from)}, {"end", int(starts[i] + to)},
                                           {"editing", m_cursorBlock == i}, {"ready", m_inline.contains(key)}};
            }
            ++i;
        }
    }
    QSet<int> changed;
    for (const auto &pair : {std::pair(&m_folds, &folds), std::pair(&folds, &m_folds)})
        for (auto it = pair.first->cbegin(); it != pair.first->cend(); ++it)
            if (!pair.second->contains(it.key()) || !(pair.second->value(it.key()) == it.value())) changed << it.key();
    auto same = [](const QList<Span> &a, const QList<Span> &b) {
        return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const Span &x, const Span &y) { return x.start == y.start && x.length == y.length && x.kind == y.kind; });
    };
    for (const auto &pair : {std::pair(&m_code, &code), std::pair(&code, &m_code)})
        for (auto it = pair.first->cbegin(); it != pair.first->cend(); ++it)
            if (!same(it.value(), pair.second->value(it.key()))) changed << it.key();
    m_folds = folds;
    m_code = code;
    for (const int number : std::as_const(changed))
        if (const QTextBlock block = document()->findBlockByNumber(number); block.isValid()) rehighlightBlock(block);
    if (m_decorations == decorations) return;
    m_decorations = decorations;
    emit decorationsChanged();
}

void Markdown::highlightBlock(const QString &text) {
    const int number = currentBlock().blockNumber();
    const int size = std::max(1, m_style.value("size").toInt());
    const QString mono = m_style.value("mono").toString();
    auto kindColor = [this](const QString &kind) { return color(kind); };
    auto applyCode = [&] {
        for (const Span &span : m_code.value(number)) {
            QTextCharFormat format = this->format(span.start);
            format.setForeground(kindColor(span.kind));
            if (span.kind == "comment") format.setFontItalic(true);
            setFormat(span.start, span.length, format);
        }
    };
    QTextCharFormat codeFormat;
    if (!mono.isEmpty()) codeFormat.setFontFamilies({mono});
    codeFormat.setProperty(QTextFormat::FontPixelSize, std::max(1, size - 1));

    if (!m_language.isEmpty()) {
        setFormat(0, int(text.size()), codeFormat);
        return applyCode();
    }
    if (m_plain) return setCurrentBlockState(Normal);

    const int previous = std::max(0, previousBlockState());
    int state = Normal;
    bool closing = false;
    if (number == 0 && text.trimmed() == "---") {
        const QTextDocument *doc = document();
        for (QTextBlock block = doc->begin().next(); block.isValid() && state == Normal; block = block.next())
            if (block.text().trimmed() == "---") state = FrontMatter;
    } else if (previous == FrontMatter) {
        closing = text.trimmed() == "---";
        state = FrontMatter;
    } else if (previous >= Fence) {
        closing = closesFence(text, (previous - Fence) % 2 ? '~' : '`', (previous - Fence) / 2);
        state = previous;
    } else if (previous == Math) {
        closing = text.trimmed().endsWith("$$");
        state = Math;
    } else if (const Opening fence = openingFence(text); fence.length) {
        state = fenceState(fence);
    } else if (opensMath(text)) {
        state = Math;
        closing = text.trimmed().size() >= 5 && text.trimmed().endsWith("$$");
    }
    setCurrentBlockState(closing ? int(Normal) : state);

    if (const auto fold = m_folds.constFind(number); fold != m_folds.cend()) {
        QTextCharFormat hidden;
        hidden.setForeground(Qt::transparent);
        hidden.setProperty(QTextFormat::FontPixelSize, 1);
        setFormat(0, int(text.size()), hidden);
        if (fold->first) {
            hidden.setProperty(QTextFormat::FontPixelSize, fold->height);
            setFormat(0, 1, hidden);
        }
        return;
    }
    if (state != Normal) {
        const bool edge = closing || previous != state;
        if (edge || state == FrontMatter) codeFormat.setForeground(color("muted"));
        setFormat(0, int(text.size()), codeFormat);
        if (!edge && state >= Fence) applyCode();
        return;
    }
    if (text.isEmpty() || text.size() > maxStyledLine) return;

    const bool editing = number == m_cursorBlock;
    QList<QTextCharFormat> formats(text.size());
    auto each = [&](qsizetype start, qsizetype length, const std::function<void(QTextCharFormat &)> &change) {
        for (qsizetype i = std::max<qsizetype>(0, start); i < std::min(start + length, text.size()); ++i) change(formats[i]);
    };
    auto mark = [&](qsizetype start, qsizetype length) {
        each(start, length, [&](QTextCharFormat &format) {
            format.setForeground(editing ? color("muted") : QColor(Qt::transparent));
            if (editing) return;
            format.setProperty(QTextFormat::FontPixelSize, 1);
            format.setFontLetterSpacingType(QFont::AbsoluteSpacing);
            format.setFontLetterSpacing(-0.5);
        });
    };

    static const QRegularExpression heading("^(#{1,6})(\\s+)(?=\\S)"), quote("^\\s*(?:>\\s?)+"), bullet("^\\s*([-*+]|\\d+[.)])\\s"), rule("^\\s*([-*_])(?:\\s*\\1){2,}\\s*$");
    if (rule.match(text).hasMatch()) {
        each(0, text.size(), [&](QTextCharFormat &format) { format.setForeground(color("muted")); });
    } else if (const auto match = heading.match(text); match.hasMatch()) {
        static const double scale[] = {1.6, 1.4, 1.2, 1.1, 1.0, 1.0};
        const int pixels = qRound(size * scale[match.capturedLength(1) - 1]);
        each(0, text.size(), [&](QTextCharFormat &format) {
            format.setProperty(QTextFormat::FontPixelSize, pixels);
            format.setFontWeight(QFont::Bold);
        });
        mark(0, match.capturedLength());
    } else if (const auto quoted = quote.match(text); quoted.hasMatch()) {
        each(0, text.size(), [&](QTextCharFormat &format) {
            format.setForeground(color("muted"));
            format.setFontItalic(true);
        });
        each(0, quoted.capturedLength(), [&](QTextCharFormat &format) { format.setForeground(color("accent")); });
    } else if (const auto task = taskLine().match(text); task.hasMatch()) {
        if (task.captured(2) != "[ ]")
            each(task.capturedEnd(), text.size(), [&](QTextCharFormat &format) {
                format.setForeground(color("muted"));
                format.setFontStrikeOut(true);
            });
        const qsizetype bullet = task.capturedStart(2) - 2;
        mark(bullet, 2);
        each(task.capturedStart(2), task.capturedLength(2), [&](QTextCharFormat &format) {
            format.setForeground(editing ? color("muted") : QColor(Qt::transparent));
            if (!mono.isEmpty()) format.setFontFamilies({mono});
        });
    } else if (const auto item = bullet.match(text); item.hasMatch()) {
        each(item.capturedStart(1), item.capturedLength(1), [&](QTextCharFormat &format) { format.setForeground(color("accent")); });
    }

    QList<bool> taken(text.size(), false);
    auto isFree = [&](qsizetype start, qsizetype length) { return !taken.mid(start, length).contains(true); };
    auto take = [&](qsizetype start, qsizetype length) {
        for (qsizetype i = start; i < start + length; ++i) taken[i] = true;
    };
    static const QRegularExpression &inlineCode = codePattern();
    for (auto it = inlineCode.globalMatch(text); it.hasNext();) {
        const auto match = it.next();
        each(match.capturedStart(), match.capturedLength(), [&](QTextCharFormat &format) {
            if (!mono.isEmpty()) format.setFontFamilies({mono});
            format.setBackground(color("surface"));
        });
        mark(match.capturedStart(), match.capturedLength(1));
        mark(match.capturedEnd() - match.capturedLength(1), match.capturedLength(1));
        take(match.capturedStart(), match.capturedLength());
    }
    for (auto it = linkPattern().globalMatch(text); it.hasNext();) {
        const auto match = it.next();
        if (!isFree(match.capturedStart(), match.capturedLength())) continue;
        const int part = match.capturedLength(4) ? 4 : 2;
        each(match.capturedStart(part), match.capturedLength(part), [&](QTextCharFormat &format) {
            format.setForeground(color("link"));
            format.setFontUnderline(true);
        });
        if (part == 4) {
            take(match.capturedStart(), match.capturedLength());
            continue;
        }
        mark(match.capturedStart(), match.capturedStart(2) - match.capturedStart());
        mark(match.capturedEnd(2), match.capturedEnd() - match.capturedEnd(2));
        take(match.capturedEnd(2), match.capturedEnd() - match.capturedEnd(2));
    }
    for (const auto &[from, to] : inlineMath(text)) {
        const QSize picture = m_inline.value("inline:" + text.mid(from + 1, to - from - 2));
        if (editing || picture.isEmpty()) {
            each(from, to - from, [&](QTextCharFormat &format) {
                if (!mono.isEmpty()) format.setFontFamilies({mono});
                format.setForeground(color("number"));
            });
        } else {
            mark(from, to - from);
            QFont font = document()->defaultFont();
            const QString family = m_style.value("family").toString();
            if (!family.isEmpty()) font.setFamily(family);
            font.setPixelSize(100);
            const int pixels = std::max(size, int(std::ceil(picture.height() * 100.0 / QFontMetricsF(font).height())));
            font.setPixelSize(pixels);
            formats[from].setProperty(QTextFormat::FontPixelSize, pixels);
            formats[from].setFontLetterSpacingType(QFont::AbsoluteSpacing);
            formats[from].setFontLetterSpacing(picture.width() + 2 - QFontMetricsF(font).horizontalAdvance(text[from]));
        }
        take(from, to - from);
    }
    using Change = std::function<void(QTextCharFormat &)>;
    static const QList<std::pair<QRegularExpression, int>> emphasis{
        {QRegularExpression("(\\*\\*|__)(?=\\S)(.+?)(?<=\\S)\\1"), 0},
        {QRegularExpression("(?<![*\\\\])(\\*)(?![*\\s])((?:[^*]|\\*\\*)+?)(?<![*\\s])\\*(?!\\*)"), 1},
        {QRegularExpression("(?<![_\\w\\\\])(_)(?![_\\s])((?:[^_]|__)+?)(?<![_\\s])_(?![_\\w])"), 1},
        {QRegularExpression("(~~)(?=\\S)(.+?)(?<=\\S)~~"), 2},
        {QRegularExpression("(==)(?=\\S)(.+?)(?<=\\S)=="), 3}};
    const Change changes[] = {[](QTextCharFormat &format) { format.setFontWeight(QFont::Bold); }, [](QTextCharFormat &format) { format.setFontItalic(true); },
                              [](QTextCharFormat &format) { format.setFontStrikeOut(true); }, [this](QTextCharFormat &format) { format.setBackground(color("highlight")); }};
    for (const auto &[pattern, kind] : emphasis) {
        for (auto it = pattern.globalMatch(text); it.hasNext();) {
            const auto match = it.next();
            const qsizetype width = match.capturedLength(1);
            if (!isFree(match.capturedStart(), width) || !isFree(match.capturedEnd() - width, width)) continue;
            each(match.capturedStart(2), match.capturedLength(2), changes[kind]);
            mark(match.capturedStart(), width);
            mark(match.capturedEnd() - width, width);
        }
    }
    if (m_spelling && m_spelling->available()) {
        static const QRegularExpression word("(?<![\\p{L}\\p{N}_])\\p{L}[\\p{L}\\p{M}'\u2019]*\\p{L}(?![\\p{L}\\p{N}_])", QRegularExpression::UseUnicodePropertiesOption);
        for (auto it = word.globalMatch(text); it.hasNext();) {
            const auto match = it.next();
            if (!isFree(match.capturedStart(), match.capturedLength()) || m_spelling->correct(match.captured())) continue;
            each(match.capturedStart(), match.capturedLength(), [&](QTextCharFormat &format) {
                format.setUnderlineStyle(QTextCharFormat::SpellCheckUnderline);
                format.setUnderlineColor(color("wrong"));
            });
        }
    }
    if (m_grammar)
        for (const Grammar::Issue &issue : m_grammar->issues(text)) {
            if (issue.start + issue.length > text.size() || !isFree(issue.start, issue.length)) continue;
            each(issue.start, issue.length, [&](QTextCharFormat &format) {
                format.setUnderlineStyle(QTextCharFormat::WaveUnderline);
                format.setUnderlineColor(color("link"));
            });
        }
    for (qsizetype i = 0; i < text.size();) {
        qsizetype end = i + 1;
        while (end < text.size() && formats[end] == formats[i]) ++end;
        setFormat(int(i), int(end - i), formats[i]);
        i = end;
    }
}

QString Markdown::load(const QString &text) {
    m_carriageReturns = text.contains("\r\n");
    return m_carriageReturns ? QString(text).replace("\r\n", "\n") : text;
}

QString Markdown::text() const {
    if (!document()) return {};
    QString text = document()->toRawText();
    text.replace(QChar::ParagraphSeparator, '\n');
    return m_carriageReturns ? text.replace("\n", "\r\n") : text;
}

QVariantMap Markdown::describe(const QString &name, const QString &content, bool plainFile) const {
    return {{"heavy", isHeavy(content)}, {"language", plainFile ? languageForFile(name, content) : QString()}};
}

QString Markdown::join(const QString &heading, const QString &separator, const QString &body) const {
    return NoteText::joinHeading(heading, separator, body);
}

QVariantMap Markdown::split(const QString &content) const {
    const auto parts = NoteText::splitHeading(content);
    return {{"heading", parts.heading}, {"separator", parts.separator}, {"body", parts.body}};
}

QString Markdown::linkAt(int position) const {
    if (!document()) return {};
    const QTextBlock block = document()->findBlock(position);
    const int column = position - block.position();
    for (auto it = linkPattern().globalMatch(block.text()); it.hasNext();) {
        const auto match = it.next();
        if (column >= match.capturedStart() && column <= match.capturedEnd()) return match.captured(3) + match.captured(4);
    }
    return {};
}

bool Markdown::isHeavy(const QString &text) {
    if (text.toUtf8().size() > 400 * 1024) return true;
    int line = 0, quotes = 0, dollars = 0, brackets = 0, parens = 0;
    bool prefix = true;
    for (const QChar c : text) {
        if (c == '\n' || c == '\r') {
            line = quotes = brackets = parens = 0;
            prefix = true;
            continue;
        }
        if (prefix && c == '>') ++quotes;
        else if (c != ' ' && c != '\t') prefix = false;
        if (c == '$') ++dollars;
        brackets = c == '[' ? brackets + 1 : 0;
        parens = c == '(' ? parens + 1 : 0;
        if (++line > 20000 || quotes > 100 || dollars > 1000 || brackets >= 500 || parens >= 500) return true;
    }
    return false;
}

QString Markdown::languageForFile(const QString &name, const QString &content) {
    static const QHash<QString, QString> languages = [] {
        QHash<QString, QString> map;
        const QList<std::pair<QString, QString>> groups{
            {"bash", "sh bash zsh ksh .bashrc .bash_profile .bash_aliases .bash_logout .profile .zshrc .zshenv .zprofile .zlogin"}, {"python", "py pyw pyi"},
            {"javascript", "js mjs cjs jsx sol"}, {"typescript", "ts tsx mts cts"}, {"ruby", "rb gemfile rakefile podfile vagrantfile brewfile"},
            {"c", "c h"}, {"cpp", "cpp cc cxx hpp hh hxx"}, {"csharp", "cs"}, {"objectivec", "m mm"}, {"go", "go"}, {"rust", "rs"}, {"swift", "swift"},
            {"kotlin", "kt kts"}, {"java", "java"}, {"php", "php"}, {"perl", "pl pm"}, {"lua", "lua"}, {"r", "r"}, {"json", "json jsonc ipynb"},
            {"yaml", "yml yaml"}, {"ini", "ini toml cfg conf .gitconfig .editorconfig"}, {"xml", "xml html htm svg plist qrc"}, {"css", "css"}, {"scss", "scss"},
            {"less", "less"}, {"sql", "sql"}, {"diff", "diff patch"}, {"graphql", "graphql gql"}, {"makefile", "mk mak make makefile gnumakefile"},
            {"vbnet", "vb"}, {"wasm", "wat wast"}};
        for (const auto &[language, names] : groups)
            for (const QString &one : names.split(' ')) map.insert(one, language);
        return map;
    }();
    const QString lower = name.toLower();
    if (const auto whole = languages.constFind(lower); lower.contains('.') ? lower.startsWith('.') && whole != languages.cend() : lower.size() > 6 && whole != languages.cend())
        return *whole;
    if (lower.contains('.'))
        if (const QString language = languages.value(lower.section('.', -1)); !language.isEmpty()) return language;
    static const QRegularExpression shebang("^#!\\s*(?:\\S*/)?(?:env\\s+(?:-\\S+\\s+|\\w+=\\S*\\s+)*)?(?:\\S*/)?([a-z-]+)");
    static const QHash<QString, QString> interpreters{{"sh", "bash"}, {"bash", "bash"}, {"zsh", "bash"}, {"dash", "bash"}, {"ksh", "bash"}, {"python", "python"},
                                                      {"node", "javascript"}, {"deno", "javascript"}, {"bun", "javascript"}, {"ruby", "ruby"}, {"perl", "perl"},
                                                      {"php", "php"}, {"lua", "lua"}, {"swift", "swift"}, {"make", "makefile"}, {"kotlin", "kotlin"}};
    return interpreters.value(shebang.match(content).captured(1));
}

QList<QList<Markdown::Span>> Markdown::highlightCode(const QString &code, const QString &language) {
    if (language.isEmpty() || code.size() > maxCode) return {};
    const QString key = language + '\n' + code;
    if (const auto cached = m_cache.constFind(key); cached != m_cache.cend()) return *cached;
    if (!m_engine) {
        QLoggingCategory::setFilterRules("qt.qml.usedbeforedeclared=false");
        m_engine = std::make_unique<QJSEngine>();
        m_engine->evaluate("var console = {log() {}, warn() {}, error() {}};");
        QFile file(":/js/highlight.min.js");
        if (file.open(QIODevice::ReadOnly))
            if (const QJSValue result = m_engine->evaluate(forQtEngine(QString::fromUtf8(file.readAll())), "highlight.min.js"); result.isError()) qWarning() << result.toString() << result.property("lineNumber").toInt();
        m_engine->evaluate("function paint(code, language) { return hljs.getLanguage(language) ? hljs.highlight(code, {language: language, ignoreIllegals: true}).value : ''; }");
    }
    const QString html = m_engine->globalObject().property("paint").call({code, language}).toString();
    static const QHash<QString, QString> kinds{
        {"comment", "comment"}, {"quote", "comment"}, {"string", "string"}, {"regexp", "string"}, {"addition", "string"}, {"symbol", "string"}, {"number", "number"},
        {"literal", "number"}, {"keyword", "keyword"}, {"meta", "keyword"}, {"selector-tag", "keyword"}, {"name", "keyword"}, {"deletion", "keyword"},
        {"type", "type"}, {"built_in", "type"}, {"attr", "type"}, {"attribute", "type"}, {"class", "type"}, {"title", "function"}, {"section", "function"}};
    static const QRegularExpression token("<span class=\"(?:hljs-)?([a-z_-]+)[^\"]*\">|</span>|&(amp|lt|gt|quot|#x27);|[^<&]+");
    QList<QList<Span>> lines(1);
    QStringList stack;
    int column = 0;
    auto add = [&](const QString &text) {
        for (qsizetype from = 0; from <= text.size();) {
            qsizetype end = text.indexOf('\n', from);
            const bool wraps = end >= 0;
            if (!wraps) end = text.size();
            const int length = int(end - from);
            if (length && !stack.isEmpty() && !stack.last().isEmpty()) lines.last() << Span{column, length, stack.last()};
            column += length;
            if (!wraps) break;
            lines << QList<Span>();
            column = 0;
            from = end + 1;
        }
    };
    for (auto it = token.globalMatch(html); it.hasNext();) {
        const auto match = it.next();
        if (match.capturedLength(1)) stack << kinds.value(match.captured(1), stack.isEmpty() ? QString() : stack.last());
        else if (match.captured() == "</span>") stack.removeLast();
        else add(match.capturedLength(2) ? QString("&") : match.captured());
    }
    if (m_cache.size() > 200) m_cache.clear();
    m_cache.insert(key, lines);
    return lines;
}
