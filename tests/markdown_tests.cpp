#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextLayout>
#include <QtTest>

#include "markdown.h"

namespace {

QTextCharFormat at(const QTextDocument &document, int position) {
    const QTextBlock block = document.findBlock(position);
    for (const auto &range : block.layout()->formats())
        if (position - block.position() >= range.start && position - block.position() < range.start + range.length) return range.format;
    return {};
}

} // namespace

class MarkdownTests : public QObject {
    Q_OBJECT

private:
    const QVariantMap m_style{{"size", 16}, {"mono", "monospace"}, {"muted", QColor(1, 1, 1)}, {"accent", QColor(2, 2, 2)}, {"link", QColor(3, 3, 3)},
                              {"surface", QColor(4, 4, 4)}, {"highlight", QColor(5, 5, 5)}, {"keyword", QColor(6, 6, 6)}, {"string", QColor(7, 7, 7)},
                              {"comment", QColor(8, 8, 8)}, {"number", QColor(9, 9, 9)}, {"type", QColor(10, 10, 10)}, {"function", QColor(11, 11, 11)}};

private slots:
    void inlineStylesHideTheirMarks() {
        const QString text = "## Big\nsome **bold *both* x** and `a*b*` [site](https://x.y/a_b_c) ==hi==";
        QTextDocument document(text);
        Markdown markdown;
        markdown.setStyle(m_style);
        markdown.attach(&document);
        QCOMPARE(at(document, 4).intProperty(QTextFormat::FontPixelSize), 22);
        QCOMPARE(at(document, 0).intProperty(QTextFormat::FontPixelSize), 1);
        QCOMPARE(at(document, text.indexOf("bold")).fontWeight(), int(QFont::Bold));
        QVERIFY(at(document, text.indexOf("both")).fontItalic() && at(document, text.indexOf("both")).fontWeight() == QFont::Bold);
        QVERIFY(!at(document, text.indexOf("b*`")).fontItalic());
        QCOMPARE(at(document, text.indexOf("**")).foreground().color(), QColor(Qt::transparent));
        QCOMPARE(at(document, text.indexOf("site")).foreground().color(), QColor(3, 3, 3));
        QCOMPARE(at(document, text.indexOf("hi=")).background().color(), QColor(5, 5, 5));
        QCOMPARE(markdown.linkAt(text.indexOf("ite")), "https://x.y/a_b_c");
        markdown.setCursor(text.indexOf("some"));
        QCOMPARE(at(document, text.indexOf("**")).foreground().color(), QColor(1, 1, 1));
        QCOMPARE(document.toPlainText(), text);
    }

    void codeIsColouredAcrossLines() {
        const QString text = "```js\nconst a = 1; /* one\ntwo */ let b = \"<&>\";\n```\n**x**";
        QTextDocument document(text);
        Markdown markdown;
        markdown.setStyle(m_style);
        markdown.attach(&document);
        QCOMPARE(at(document, text.indexOf("const")).foreground().color(), QColor(6, 6, 6));
        QCOMPARE(at(document, text.indexOf("two")).foreground().color(), QColor(8, 8, 8));
        QCOMPARE(at(document, text.indexOf(">\"") + 1).foreground().color(), QColor(7, 7, 7));
        QCOMPARE(at(document, text.indexOf("x**")).fontWeight(), int(QFont::Bold));
        QTextCursor cursor(&document);
        cursor.insertText("intro\n");
        QCOMPARE(at(document, document.toPlainText().indexOf("const")).foreground().color(), QColor(6, 6, 6));
    }

    void aLanguageInsideAnotherKeepsItsPlace() {
        Markdown markdown;
        const auto lines = markdown.highlightCode("$ echo hi\n$ ls", "shell");
        QCOMPARE(lines.size(), 2);
        QVERIFY(std::any_of(lines[0].begin(), lines[0].end(), [](const auto &span) { return span.start == 2 && span.length == 4 && span.kind == "type"; }));
        QVERIFY(std::any_of(lines[1].begin(), lines[1].end(), [](const auto &span) { return span.start == 2 && span.length == 2 && span.kind == "type"; }));
    }

    void everyLanguageColours_data() {
        QTest::addColumn<QString>("code");
        const QList<std::pair<const char *, const char *>> samples{
            {"bash", "if true; then echo \"x\"; fi"}, {"python", "def f(a): return 1 # c"}, {"javascript", "const a = 1"}, {"typescript", "let a: string = 'b'"}, {"ruby", "def a; 1; end"},
            {"c", "int main(void) { return 0; }"}, {"cpp", "class A { int b = 1; };"}, {"csharp", "public class A { }"}, {"objectivec", "@interface A : B\n@end"}, {"go", "func main() { return }"},
            {"rust", "fn main() { let a = 1; }"}, {"swift", "func a() -> Int { return 1 }"}, {"kotlin", "fun main() { val a = 1 }"}, {"java", "public class A { int b = 1; }"}, {"php", "<?php echo 1; ?>"},
            {"perl", "my $a = 1; print \"b\";"}, {"lua", "local a = 1"}, {"r", "f <- function(x) TRUE"}, {"json", "{\"a\": 1}"}, {"yaml", "a: 1 # c"}, {"ini", "[a]\nb = 1"}, {"xml", "<a b=\"c\">d</a>"},
            {"css", "a { color: red; }"}, {"scss", "$a: 1px; b { c: $a; }"}, {"less", "@a: 1px;"}, {"sql", "SELECT a FROM b WHERE c = 1"}, {"diff", "+a\n-b"}, {"graphql", "query A { b }"}, {"makefile", "a: b\n\techo $(C)"},
            {"vbnet", "Dim a As Integer = 1"}, {"wasm", "(module (func))"}};
        for (const auto &[language, code] : samples) QTest::newRow(language) << QString(code);
    }

    void everyLanguageColours() {
        QFETCH(QString, code);
        static Markdown markdown;
        int spans = 0;
        for (const auto &line : markdown.highlightCode(code, QTest::currentDataTag())) spans += line.size();
        QVERIFY(spans > 0);
    }

    void renderedBlocksFoldAwayFromTheCursor() {
        const QString text = "a\n```mermaid\ngraph TD\n```\n| A | B |\n|:-:|--:|\n| 1 | x\\|y |\n$$\nx^2\n$$\n![pic](.n/p.png)\n- [x] done";
        QTextDocument document(text);
        const bool undo = document.isUndoAvailable();
        Markdown markdown;
        markdown.setStyle(m_style);
        markdown.attach(&document);
        QStringList types;
        for (const QVariant &item : markdown.decorations()) types << item.toMap()["type"].toString() + ":" + item.toMap()["source"].toString().section('\n', 0, 0);
        QCOMPARE(types, (QStringList{"mermaid:graph TD", "table:| A | B |", "math:x^2", "image:.n/p.png", "task:"}));
        const QVariantMap table = markdown.decorations()[1].toMap();
        QCOMPARE(table["align"].toStringList(), (QStringList{"center", "right"}));
        QCOMPARE(table["rows"].toList()[1].toStringList(), (QStringList{"1", "x|y"}));
        const int diagram = int(text.indexOf("```mermaid"));
        markdown.setBlockHeight("mermaid:graph TD", 240);
        QCOMPARE(at(document, diagram).intProperty(QTextFormat::FontPixelSize), 240);
        QCOMPARE(at(document, diagram + 1).intProperty(QTextFormat::FontPixelSize), 1);
        markdown.setCursor(diagram + 12);
        QCOMPARE(at(document, diagram).intProperty(QTextFormat::FontPixelSize), 15);
        QVERIFY(markdown.decorations()[0].toMap()["editing"].toBool());
        QCOMPARE(document.toPlainText(), text);
        QCOMPARE(document.isUndoAvailable(), undo);
    }

    void misspellingsAreUnderlined() {
        QTemporaryDir dir;
        for (const auto &[name, text] : {std::pair("en_US.aff", "SET UTF-8\nTRY abcdefghijklmnopqrstuvwxyz\n"), std::pair("en_US.dic", "2\nhello\nworld\n")}) {
            QFile file(dir.filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(text);
        }
        Spelling spelling("en_US", {dir.path()}, dir.filePath("words"));
        QVERIFY(spelling.available());
        QTextDocument document("hello wrld `wrld`");
        Markdown markdown;
        markdown.setStyle(m_style);
        markdown.attach(&document);
        markdown.setSpelling(&spelling);
        QCOMPARE(at(document, 0).underlineStyle(), QTextCharFormat::NoUnderline);
        QCOMPARE(at(document, 7).underlineStyle(), QTextCharFormat::SpellCheckUnderline);
        QCOMPARE(at(document, 13).underlineStyle(), QTextCharFormat::NoUnderline);
        QCOMPARE(spelling.suggestions("wrld"), QStringList{"world"});
        spelling.learn("wrld");
        QCOMPARE(at(document, 7).underlineStyle(), QTextCharFormat::NoUnderline);
        QVERIFY(Spelling("en_US", {dir.path()}, dir.filePath("words")).correct("wrld"));
        QVERIFY(!Spelling("en_US", {dir.filePath("none")}, dir.filePath("words")).available());
    }

    void autocorrectOnlyMakesTheObviousFix() {
        QTemporaryDir dir;
        for (const auto &[name, text] : {std::pair("en_US.aff", "SET UTF-8\nTRY abcdefghijklmnopqrstuvwxyz\n"), std::pair("en_US.dic", "6\nthe\nworld\ncat\ncar\nreceived\nhello\n")}) {
            QFile file(dir.filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(text);
        }
        const Spelling spelling("en_US", {dir.path()}, dir.filePath("words"));
        QCOMPARE(spelling.autocorrect("teh"), "the");
        QCOMPARE(spelling.autocorrect("wrld"), "world");
        QCOMPARE(spelling.autocorrect("recieved"), "received");
        QCOMPARE(spelling.autocorrect("cax"), "");
        QCOMPARE(spelling.autocorrect("wRLD"), "");
        QCOMPARE(spelling.autocorrect("hello"), "");
    }

    void grammarIssuesLandOnTheirWords() {
        const QString text = QString::fromUtf8("T\u00e9 \U0001F389 x\nThis is an test and `an test`.");
        const QByteArray json = R"([{"lints":[{"rule":"AnA","kind":"Miscellaneous","span":{"char_start":15,"char_end":17},"message":"Wrong article","suggestions":["Replace with: “a”","Remove error"]},{"rule":"AnA","kind":"Miscellaneous","span":{"char_start":28,"char_end":30},"message":"In code","suggestions":[]},{"rule":"SpellCheck","kind":"Spelling","span":{"char_start":0,"char_end":2},"message":"x","suggestions":[]}]}])";
        const auto lines = Grammar::parse(json, text);
        QCOMPARE(lines.size(), 1);
        const auto issues = lines.value(text.section('\n', 1));
        QCOMPARE(issues.size(), 2);
        QCOMPARE(text.section('\n', 1).mid(issues[0].start, issues[0].length), "an");
        QCOMPARE(issues[0].replacements, QStringList{"a"});

        QTemporaryDir dir;
        QFile script(dir.filePath("harper"));
        QVERIFY(script.open(QIODevice::WriteOnly));
        script.write("#!/bin/sh\ncat >/dev/null\ncat <<'END'\n" + json + "\nEND\n");
        script.close();
        script.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        Grammar grammar(script.fileName());
        QTextDocument document(text);
        Markdown markdown;
        markdown.setStyle(m_style);
        markdown.attach(&document);
        markdown.setGrammar(&grammar);
        const int at1 = int(text.indexOf("an test")), at2 = int(text.lastIndexOf("an test"));
        QTRY_COMPARE_WITH_TIMEOUT(at(document, at1).underlineStyle(), QTextCharFormat::WaveUnderline, 5000);
        QCOMPARE(at(document, at2).underlineStyle(), QTextCharFormat::NoUnderline);
        QCOMPARE(markdown.issueAt(at1 + 1)["message"].toString(), "Wrong article");
        QVERIFY(markdown.issueAt(at2 + 1).isEmpty());
        QTextDocument words(QString::fromUtf8("a\n\u00e9t\u00e9 don't."));
        markdown.attach(&words);
        QCOMPARE(markdown.wordAt(3), (QVariantList{2, 5}));
        QCOMPARE(markdown.wordAt(11), (QVariantList{6, 11}));
        QVERIFY(!Grammar("/nonexistent").issues(text).size());
    }

    void inlineFormulasTakeTheirWidth() {
        const QString text = "Area $\\pi r^2$ costs $5 and `$x$`\nnext";
        QTextDocument document(text);
        Markdown markdown;
        markdown.setStyle(m_style);
        markdown.attach(&document);
        QCOMPARE(markdown.decorations().size(), 1);
        const QVariantMap item = markdown.decorations().first().toMap();
        QCOMPARE(item["source"].toString(), "\\pi r^2");
        QCOMPARE(at(document, 6).foreground().color(), QColor(9, 9, 9));
        QVERIFY(!markdown.isProse(8) && markdown.isProse(2) && !markdown.isProse(int(text.indexOf("x$"))));
        markdown.setInlineSize(item["key"].toString(), 40, 18);
        QCOMPARE(at(document, 6).intProperty(QTextFormat::FontPixelSize), 1);
        QVERIFY(at(document, 5).fontLetterSpacing() > 20);
        markdown.setCursor(3);
        QCOMPARE(at(document, 6).foreground().color(), QColor(9, 9, 9));
        markdown.setCursor(int(text.indexOf("next")));
        QCOMPARE(at(document, 6).intProperty(QTextFormat::FontPixelSize), 1);
        QCOMPARE(document.toPlainText(), text);
    }

    void aFormulaFollowedByTextIsNotABlock() {
        const QString text = "$$a$$ and more\n**bold**\n$$b$$";
        QTextDocument document(text);
        Markdown markdown;
        markdown.setStyle(m_style);
        markdown.attach(&document);
        QCOMPARE(markdown.decorations().size(), 1);
        QCOMPARE(markdown.decorations().first().toMap()["source"].toString(), "b");
        QCOMPARE(at(document, text.indexOf("bold")).fontWeight(), int(QFont::Bold));
    }

    void languagesAndHeavyNotes() {
        QCOMPARE(Markdown::languageForFile("a.test.ts"), "typescript");
        QCOMPARE(Markdown::languageForFile("Makefile"), "makefile");
        QCOMPARE(Markdown::languageForFile("run", "#!/usr/bin/env -S python3 -u\n"), "python");
        QCOMPARE(Markdown::languageForFile(".zshrc"), "bash");
        QCOMPARE(Markdown::languageForFile("notes.txt"), "");
        QVERIFY(!Markdown::isHeavy(QString("word ").repeated(1000)));
        QVERIFY(Markdown::isHeavy(QString(20001, 'x')));
        QVERIFY(Markdown::isHeavy(QString(500, '[')));
        QVERIFY(Markdown::isHeavy(QString("a\n").repeated(210000)));
    }
};

QTEST_MAIN(MarkdownTests)
#include "markdown_tests.moc"
