// The rules that decide what lands on disk. The cases come from EdgeMark's own
// EdgeStorageLogicTests (GPL-3.0), so both apps agree on every file.
#include <QTemporaryDir>
#include <QtTest>

#include "filerules.h"
#include "notetext.h"
#include "sidecar.h"

namespace {
const QString legacy = "---\nid: 4F1C2A3B-0D9E-4A7B-8C6D-112233445566\ntitle: Old Note\ncreated: 2025-01-01T10:00:00Z\n"
                       "modified: 2025-01-02T10:00:00Z\ntags: [red, blue]\n---\n\n# Old Note\n\nBody.";
const QString uuid = "4F1C2A3B-0D9E-4A7B-8C6D-112233445566";

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

QByteArray read(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}
} // namespace

class StorageTests : public QObject {
    Q_OBJECT

private slots:
    void aNewTitleReplacesTheOldOne() {
        const QList<std::pair<QString, QString>> cases{
            {"## Old\r\n\r\nx", "## New\r\n\r\nx"},
            {"plain\n# Later", "# New\n\nplain\n# Later"},
            {"", "# New\n\n"},
            {"---\ntitle: \"Old\"\ntags: a\n---\n# Body", "---\ntitle: \"New\"\ntags: a\n---\n# Body"},
            {"---\n# comment\ntags: a\n---\n# Old\n", "---\n# comment\ntags: a\n---\n# New\n"}};
        for (const auto &[before, after] : cases) {
            QCOMPARE(NoteText::withTitle(before, "New"), after);
            QCOMPARE(NoteText::title(after), "New");
        }
    }

    void legacyFrontMatterIsStripped() {
        const auto parsed = NoteText::legacyFrontMatter(legacy);
        QVERIFY(parsed);
        QCOMPARE(parsed->metadata.value("title"), "Old Note");
        QCOMPARE(parsed->metadata.value("tags"), "[red, blue]");
        QCOMPARE(parsed->body, "# Old Note\n\nBody.");
        QCOMPARE(NoteText::strippingLegacyFrontMatter(QString(legacy).replace("\n", "\r\n")), "# Old Note\r\n\r\nBody.");
    }

    void theUsersOwnFrontMatterStays() {
        for (const QString text : {"---\ntitle: Mine\nauthor: Ana\nfolder: Elsewhere\n---\n\n# Mine\n",
                                   "---\nid: my-post\n---\nbody", "---\n\nSome prose after a rule.\n",
                                   "---\nFirst paragraph.\n\n---\nSecond paragraph.\n"})
            QCOMPARE(NoteText::strippingLegacyFrontMatter(text), text);
        QCOMPARE(NoteText::title("---\nFirst paragraph.\n\n---\nSecond paragraph.\n"), "---");
        QCOMPARE(NoteText::frontMatter("---\ntrashedAt: 2025-01-01T10:00:00Z\noriginalPath: Work/Projects\n---")
                     ->metadata.value("originalPath"), "Work/Projects");
        for (const QString text : {"---\nid: 4F1C2A3B-0D9E-4A7B-8C6D-112233445566\n", "---", ""})
            QVERIFY(!NoteText::frontMatter(text));
    }

    void frontMatterCloses() {
        QCOMPARE(NoteText::frontMatterCloseLine("---\ntitle: X\n---\n\nBody.\n"), 13);
        QCOMPARE(NoteText::frontMatterCloseLine("---\ntitle: X\n...\nBody"), 13);
        QVERIFY(NoteText::frontMatterCloseLine("---  \r\ntitle: X\r\n---\t\r\nBody\r\n") > 0);
        QVERIFY(NoteText::frontMatterCloseLine("---\ntags: [red]\n# note\naliases:\n  - one\n- two\n\n\"quoted key\": yes\n---\n") > 0);
        for (const QString text : {"---\nSome prose here.\n---\n", "---\n\nNote that: this is prose\n---\n", "---\n",
                                   "---\n\nBody", "---\ntitle: X\nBody", "----\ntitle: X\n----\n", "---\n---\nBody",
                                   "\n---\ntitle: X\n---\n", "# Title\n\n---\ntitle: X\n---\n"})
            QCOMPARE(NoteText::frontMatterCloseLine(text), -1);
    }

    void titles() {
        QCOMPARE(NoteText::firstLine("# A\r\nb\r\n"), "# A");
        QCOMPARE(NoteText::firstLine("# A\rb"), "# A");
        QCOMPARE(NoteText::firstLine("\r\nrest"), "");
        QCOMPARE(NoteText::title("# 17 CRLF\r\n\r\nBody\r\n"), "17 CRLF");
        QCOMPARE(NoteText::title("## Plain\nx"), "Plain");
        QCOMPARE(NoteText::title(""), "Untitled");
        QCOMPARE(NoteText::title("#"), "Untitled");
        QCOMPARE(NoteText::title("---\ntitle: \"From YAML\"\n---\n# Heading\n"), "From YAML");
        QCOMPARE(NoteText::title("---\nauthor: Ana\ntags:\n  - a\n---\n# Heading\n"), "Heading");
    }

    void fileNames() {
        QCOMPARE(NoteText::sanitizeForFilename("2026-11-03 Felipe"), "2026-11-03-Felipe");
        QCOMPARE(NoteText::sanitizeForFilename("a/b: c"), "a-b-c");
        QCOMPARE(NoteText::sanitizeForFilename("   "), "Untitled");
        const QString cut = NoteText::sanitizeForFilename(QString::fromUtf8("👩‍💻").repeated(60));
        QVERIFY(cut.toUtf8().size() <= 248);
        QCOMPARE(cut, QString::fromUtf8("👩‍💻").repeated(248 / 11));
    }

    void assetFolders() {
        QCOMPARE(NoteText::safeAssetStem("10-Q3)-results"), "10-Q3--results");
        QCOMPARE(NoteText::safeAssetStem("a(b)[c]{d}`e"), "a-b--c--d--e");
        QCOMPARE(NoteText::safeAssetPath(".10-Q3)-results/IMG-chart.png"), ".10-Q3--results/IMG-chart.png");
        for (const QString path : {".Plain/IMG-1.png", "img/plain.png", ".no-slash"})
            QVERIFY(NoteText::safeAssetPath(path).isEmpty());
    }

    void headingsRoundTrip() {
        for (const QString text : {"# 17 CRLF\r\n\r\nFirst line.\r\nSecond.\r\n", "# T\nbody", "# T\n\n\n\nbody\n",
                                   "# T\n\n", "# T", "#", "no heading\n\nbody", ""}) {
            const auto parts = NoteText::splitHeading(text);
            QCOMPARE(NoteText::joinHeading(parts.heading, parts.separator, parts.body), text);
        }
        QCOMPARE(NoteText::splitHeading("# 17 CRLF\r\n\r\nBody\r\n").separator, "\r\n\r\n");
        QCOMPARE(NoteText::joinHeading("# T", "", "typed"), "# T\n\ntyped");
    }

    void legacyEncodings() {
        QCOMPARE(NoteText::decodeLegacyEncoding("caf\xE9 \x93q\x94 \x80"), QString::fromUtf8("café “q” €"));
        QCOMPARE(NoteText::decodeLegacyEncoding("A\x81" "B").size(), 3);
    }

    void encryptedNames() {
        QVERIFY(FileRules::isEncrypted("script.py.age"));
        QVERIFY(!FileRules::isEncrypted(".age"));
        QVERIFY(!FileRules::isEncrypted("page"));
        QVERIFY(FileRules::isEncryptedMarkdown("Title.md.age"));
        QVERIFY(!FileRules::isEncryptedMarkdown("script.py.age"));
        QCOMPARE(FileRules::plainName("data.json.age"), "data.json");
        QCOMPARE(FileRules::stem("v1.2.md.age"), "v1.2");
        QCOMPARE(FileRules::stem("v1.2.md"), "v1.2");
        QCOMPARE(FileRules::lockedTitle(uuid + "_My-Note.md.age", true), "My-Note");
        QCOMPARE(FileRules::lockedTitle(uuid + "_My-Note.md.age", false), uuid + "_My-Note");
        QCOMPARE(FileRules::lockedTitle("Plain.md.age", true), "Plain");
    }

    void encryptedTagsRoundTrip() {
        QCOMPARE(FileRules::embedTags({}, "# Title\nbody"), "# Title\nbody");
        QCOMPARE(FileRules::embedTags({"red", "blue"}, "text"), "<!-- edgemark-tags: red, blue -->\ntext");
        for (const QString text : {"", "# Title\nbody", "<!-- edgemark-tags: blue -->\n# Title"})
            for (const QStringList &tags : {QStringList(), QStringList{"red"}, QStringList{"red", "green"}}) {
                const auto parts = FileRules::extractTags(FileRules::embedTags(tags, text));
                QCOMPARE(parts.tags, tags);
                QCOMPARE(parts.text, text);
            }
        for (const QString text : {"# Title\n<!-- edgemark-tags: red -->\nmore", "<!-- a note to self -->\n# Title",
                                   "<!-- edgemark-tags: red -->"})
            QCOMPARE(FileRules::extractTags(text).text, text);
        QCOMPARE(FileRules::extractTags("<!-- edgemark-tags: red -->\r\n# T\r\n").text, "# T\r\n");
    }

    void onlyUnusedImagesAreOrphans() {
        const QString image = "IMG-" + uuid + ".png";
        QCOMPARE(FileRules::orphanedImages({image}, "no images", {}), QStringList{image});
        QCOMPARE(FileRules::orphanedImages({image}, "![](.Note/" + image + ")", {}), QStringList());
        QCOMPARE(FileRules::orphanedImages({image}, "", {"x", "![](.Note/" + image + ")"}), QStringList());
        QCOMPARE(FileRules::orphanedImages({".DS_Store", "notes.txt", "photo.png", "IMG-.png", "IMG-abc", "img-abc.png",
                                            "IMG-abc.png.bak", "IMG-(1).png", "IMG-a.b.png"}, "", {}), QStringList());
    }

    void gistTextFiles() {
        for (const QString name : {"Graph.agda", "mix.exs", "data.json", "LICENSE", "Makefile", "x.unknownext"})
            QVERIFY2(FileRules::isEditableGistText(name, "one\r\ntwo\tok\n"), qPrintable(name));
        for (const QString name : {"README.md", ".gitignore", "logo.png", ""})
            QVERIFY2(!FileRules::isEditableGistText(name, "text"), qPrintable(name));
        QVERIFY(!FileRules::isEditableGistText("a.rs", QByteArray("f\0n", 3)));
        QVERIFY(!FileRules::isEditableGistText("a.txt", "\xFF\xFE" "A"));
        QVERIFY(!FileRules::isEditableGistText("blob", "A\x01" "B"));
        QVERIFY(FileRules::isEditableGistText("build.log", "\x1b[0m\n"));
        QVERIFY(FileRules::isEditableGistText("big.txt", QByteArray(FileRules::maxGistBytes, 'a')));
        QVERIFY(!FileRules::isEditableGistText("big.txt", QByteArray(FileRules::maxGistBytes + 1, 'a')));
    }

    void bytesSurviveDecoding() {
        for (const QByteArray bytes : {"\xEF\xBB\xBF" "a\r\nb", "a\r\n", "a\n\n", ""})
            QCOMPARE(FileRules::decodeUtf8(bytes)->toUtf8(), bytes);
        QVERIFY(!FileRules::decodeUtf8("\xEF\xBB\xBF\xFF"));
    }

    void gistRenames() {
        QCOMPARE(FileRules::renamedGistFile("solver", "py"), "solver.py");
        QCOMPARE(FileRules::renamedGistFile(" solver.py ", "py"), "solver.py");
        QCOMPARE(FileRules::renamedGistFile("Solver.PY", "py"), "Solver.PY");
        QCOMPARE(FileRules::renamedGistFile("solver.rs", "py"), "solver.rs.py");
        QCOMPARE(FileRules::renamedGistFile("COPYING", ""), "COPYING");
        for (const QString &typed : {QString(), QString("  "), QString(".hidden"), QString("a/b"), QString("a:b"),
                                     QString("tab\there"), QString(300, 'x')})
            QVERIFY(FileRules::renamedGistFile(typed, "md").isEmpty());
    }

    void listOrder() {
        const auto day = [](int n) { return QDateTime::fromSecsSinceEpoch(n * 86400); };
        QList<FileRules::Row> rows{{"empty", {}}, {"Alpha", day(1)}, {"beta", day(2)}};
        auto sorted = [&](bool byName, bool ascending) {
            std::sort(rows.begin(), rows.end(), [&](auto &a, auto &b) { return FileRules::precedes(a, b, byName, ascending); });
            QStringList names;
            for (const auto &row : rows) names << row.name;
            return names;
        };
        QCOMPARE(sorted(false, false), (QStringList{"beta", "Alpha", "empty"}));
        QCOMPARE(sorted(false, true), (QStringList{"Alpha", "beta", "empty"}));
        QCOMPARE(sorted(true, true), (QStringList{"Alpha", "beta", "empty"}));
        QVERIFY(!FileRules::precedes({"Notes", {}}, {"notes", {}}, true, false));
    }

    void sidecarRoundTripsByteForByte() {
        QTemporaryDir dir;
        QDir(dir.path()).mkpath(".edgemark");
        const QByteArray json =
            "{\n  \"folders\" : {\n    \"Work\\/A\" : {\n      \"color\" : \"blue\"\n    }\n  },\n  \"notes\" : {\n"
            "    \"4F1C2A3B-0D9E-4A7B-8C6D-112233445566\" : {\n      \"createdAt\" : \"2025-01-01T10:00:00Z\",\n"
            "      \"later\" : true,\n      \"modifiedAt\" : \"2025-01-02T10:00:00Z\",\n      \"path\" : \"Work\\/A\\/Caf\xC3\xA9.md\",\n"
            "      \"savedAt\" : \"2025-01-02T10:00:00Z\",\n      \"tags\" : [\n        \"red\"\n      ]\n    }\n  },\n"
            "  \"trash\" : {\n\n  },\n  \"version\" : 2\n}";
        QVERIFY(write(dir.filePath(".edgemark/meta.json"), json));
        Sidecar sidecar(dir.path());
        QVERIFY(sidecar.load());
        QCOMPARE(sidecar.noteIdForPath(QString::fromUtf8("Work/A/Café.md")), uuid);
        QVERIFY(sidecar.save());
        QCOMPARE(read(sidecar.path()), json);

        sidecar.renameFolder("Work", "Job");
        QCOMPARE(sidecar.folderColors.keys(), QStringList{"Job/A"});
        sidecar.removeFolder("Job");
        QVERIFY(sidecar.folderColors.isEmpty());
    }

    void savingKeepsWhatAnotherComputerWrote() {
        QTemporaryDir dir;
        auto note = [](const QString &path, int day) {
            const QDateTime at(QDate(2025, 1, day), QTime(10, 0), QTimeZone::UTC);
            return Sidecar::Note{path, at, at, at, {}, {}};
        };
        Sidecar here(dir.path());
        here.notes = {{"A", note("a.md", 1)}, {"B", note("b.md", 1)}, {"C", note("c.md", 1)}};
        QVERIFY(here.save());
        Sidecar there(dir.path());
        QVERIFY(there.load());
        there.notes["A"] = note("a.md", 5);
        there.notes["A"].tags = QStringList{"red"};
        there.notes.remove("B");
        there.notes["D"] = note("d.md", 1);
        there.folderColors["Work"] = "blue";
        QVERIFY(there.save());
        here.notes["A"] = note("a.md", 3);
        here.notes["C"] = note("moved.md", 4);
        QVERIFY(here.save());
        Sidecar after(dir.path());
        QVERIFY(after.load());
        QCOMPARE(after.notes.keys(), (QStringList{"A", "C", "D"}));
        QCOMPARE(after.notes["A"].tags, QStringList{"red"});
        QCOMPARE(after.notes["C"].path, "moved.md");
        QCOMPARE(after.folderColors.value("Work"), "blue");
        QCOMPARE(here.notes.keys(), after.notes.keys());
    }

    void anUnreadableSidecarIsNeverReplaced() {
        QTemporaryDir dir;
        QDir(dir.path()).mkpath(".edgemark");
        for (const QByteArray broken : {"<<<<<<< HEAD\n{}\n", "{\"notes\": {\"A\": {\"path\": \"x.md\"}}}"}) {
            QVERIFY(write(dir.filePath(".edgemark/meta.json"), broken));
            Sidecar sidecar(dir.path());
            QString error;
            QVERIFY(!sidecar.load(&error));
            QVERIFY(!error.isEmpty());
            QVERIFY(!sidecar.save());
            QCOMPARE(read(sidecar.path()), broken);
        }
    }
};

QTEST_GUILESS_MAIN(StorageTests)
#include "storage_tests.moc"
