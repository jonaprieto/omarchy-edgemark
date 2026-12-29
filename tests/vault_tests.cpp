#include <QTemporaryDir>
#include <QtTest>

#include "vault.h"

namespace {
bool put(const QString &path, const QByteArray &contents) {
    QDir().mkpath(QFileInfo(path).path());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

QByteArray get(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("<missing>");
}

Note fresh(const QString &title, const QString &body = "text", const QString &folder = {}) {
    Note note;
    note.id = Vault::newId();
    note.title = title;
    note.content = "# " + title + "\n\n" + body;
    note.folder = folder;
    note.createdAt = note.modifiedAt = QDateTime::currentDateTimeUtc();
    return note;
}
} // namespace

class VaultTests : public QObject {
    Q_OBJECT

private slots:
    void init() {
        m_dir.reset(new QTemporaryDir);
        m_vault.reset(new Vault(m_dir->path()));
        QVERIFY(m_vault->open());
    }

    void notesRoundTrip() {
        Note note = fresh("Café: plan", "line\r\nline", "Work/Ideas");
        note.tags = {"red", "blue"};
        QVERIFY(m_vault->write(note));
        QCOMPARE(note.savedFilename, "Café-plan.md");

        Vault again(m_dir->path());
        QVERIFY(again.open());
        const auto notes = again.loadNotes();
        QCOMPARE(notes.size(), 1);
        QCOMPARE(notes[0].id, note.id);
        QCOMPARE(notes[0].content, note.content);
        QCOMPARE(notes[0].tags, note.tags);
        QCOMPARE(again.folders(), (QStringList{"Work", "Work/Ideas"}));
    }

    void loadingAKnownVaultChangesNothing() {
        Note note = fresh("One");
        QVERIFY(m_vault->write(note));
        const QByteArray before = get(m_vault->sidecar().path());
        Vault again(m_dir->path());
        QVERIFY(again.open());
        again.loadNotes();
        again.loadTrashedNotes();
        QCOMPARE(get(m_vault->sidecar().path()), before);
    }

    void aNewTitleRenamesTheFileAndItsImages() {
        Note note = fresh("Old (1)");
        QVERIFY(m_vault->write(note));
        const auto image = m_vault->saveImage("png", "png", note);
        QVERIFY(image);
        note.content = "# New\n\n" + *image;
        note.title = "New";
        QVERIFY(m_vault->write(note));
        QVERIFY(!QFile::exists(m_dir->filePath("Old-(1).md")));
        QVERIFY(get(m_dir->filePath("New.md")).contains("](.New/IMG-"));
        QVERIFY(!QFile::exists(m_dir->filePath(".Old--1-")));
        m_vault->cleanImages(note, {});
        QCOMPARE(QDir(m_dir->filePath(".New")).entryList(QDir::Files).size(), 1);
        note.content = "# New\n";
        m_vault->cleanImages(note, {});
        QVERIFY(!QFile::exists(m_dir->filePath(".New")));
    }

    void anExistingFileIsNeverOverwritten() {
        QVERIFY(put(m_dir->filePath("Taken.md"), "mine"));
        Note note = fresh("Taken");
        QVERIFY(!m_vault->write(note));
        Note other = fresh("Other");
        QVERIFY(m_vault->write(other));
        other.title = "Taken";
        QVERIFY(m_vault->write(other));
        QCOMPARE(other.savedFilename, "Other.md");
        QCOMPARE(get(m_dir->filePath("Taken.md")), "mine");
    }

    void trashAndRestore() {
        Note note = fresh("Gone", "bytes", "Work");
        QVERIFY(m_vault->write(note));
        note.content += "\n" + *m_vault->saveImage("png", "png", note);
        QVERIFY(m_vault->write(note));
        const QString content = note.content;
        QVERIFY(m_vault->trash(note));
        QVERIFY(!QFile::exists(m_dir->filePath("Work/Gone.md")));
        QVERIFY(QFile::exists(m_vault->trashRoot() + "/" + note.id + "_Gone.md"));

        auto trashed = m_vault->loadTrashedNotes();
        QCOMPARE(trashed.size(), 1);
        QCOMPARE(trashed[0].folder, "Work");
        QVERIFY(put(m_dir->filePath("Work/Gone.md"), "someone else's"));
        QVERIFY(m_vault->restore(trashed[0]));
        QCOMPARE(get(m_dir->filePath("Work/Gone.md")), "someone else's");
        QCOMPARE(get(m_dir->filePath("Work/Gone 2.md")), QString(content).replace("(.Gone/", "(.Gone 2/").toUtf8());
        QVERIFY(m_vault->sidecar().trash.isEmpty());
    }

    void foldersTrashAndRestore() {
        Note note = fresh("Deep", "x", "Work/Sub");
        QVERIFY(m_vault->write(note));
        QVERIFY(m_vault->renameFolder("Work", "Job"));
        QCOMPARE(m_vault->sidecar().notes.value(note.id).path, "Job/Sub/Deep.md");
        QVERIFY(m_vault->trashFolder("Job"));
        QVERIFY(m_vault->loadNotes().isEmpty());
        const auto folders = m_vault->loadTrashedFolders();
        QCOMPARE(folders.size(), 1);
        QCOMPARE(folders[0].originalPath, "Job");
        QCOMPARE(folders[0].notes.size(), 1);
        QCOMPARE(folders[0].notes[0].id, note.id);
        QVERIFY(m_vault->restoreFolder(folders[0]));
        QCOMPARE(m_vault->loadNotes().value(0).id, note.id);
        QVERIFY(!QFile::exists(m_dir->filePath("Job/.folder.md")));
    }

    void legacyNotesKeepTheirIdentity() {
        const QString id = "4F1C2A3B-0D9E-4A7B-8C6D-112233445566";
        QVERIFY(put(m_dir->filePath("Old-Note.md"), "---\nid: " + id.toUtf8() + "\ntitle: Old Note\ncreated: 2025-01-01T10:00:00Z\n"
                                                    "modified: 2025-01-02T10:00:00Z\ntags: [red, nope]\n---\n\n# Old Note\n"));
        const auto notes = m_vault->loadNotes();
        QCOMPARE(notes[0].id, id);
        QCOMPARE(notes[0].tags, QStringList{"red"});
        QCOMPARE(notes[0].content, "# Old Note\n");
        QCOMPARE(notes[0].createdAt.toUTC().date(), QDate(2025, 1, 1));
    }

    void gistFilesKeepTheirNamesAndBytes() {
        const QByteArray code = "\xEF\xBB\xBF# not a title\r\n";
        QVERIFY(put(m_dir->filePath("Gists/tools/run.py"), code));
        QVERIFY(put(m_dir->filePath("Gists/tools/logo.png"), "png"));
        QVERIFY(put(m_dir->filePath("Work/run.py"), "x"));
        auto notes = m_vault->loadNotes();
        QCOMPARE(notes.size(), 1);
        QCOMPARE(notes[0].title, "run.py");
        QVERIFY(notes[0].isPlainText());
        QVERIFY(m_vault->write(notes[0]));
        QCOMPARE(get(m_dir->filePath("Gists/tools/run.py")), code);
    }

    void duplicateTitlesAreNumbered() {
        QVERIFY(put(m_dir->filePath("a.md"), "# Same\n\none"));
        QVERIFY(put(m_dir->filePath("b.md"), "# Same\n\ntwo"));
        const auto notes = m_vault->loadNotes();
        QStringList titles{notes[0].title, notes[1].title};
        titles.sort();
        QCOMPARE(titles, (QStringList{"Same", "Same 2"}));
        QVERIFY(get(m_dir->filePath("Same-2.md")).startsWith("# Same 2\n\n"));
    }

    void numberingChangesOnlyTheTitleLine() {
        QVERIFY(put(m_dir->filePath("a.md"), "Shopping\n\n# Monday\n"));
        QVERIFY(put(m_dir->filePath("b.md"), "Shopping\n\n```c\n#include <x.h>\n```\n"));
        m_vault->loadNotes();
        const QByteArray both = get(m_dir->filePath("a.md")) + get(m_dir->filePath("b.md")) + get(m_dir->filePath("Shopping-2.md"));
        QVERIFY2(both.contains("\n# Monday\n"), both);
        QVERIFY2(both.contains("\n#include <x.h>\n"), both);
        QVERIFY2(both.contains("# Shopping 2\n\nShopping\n"), both);
        const auto again = m_vault->loadNotes();
        QCOMPARE(QSet<QString>({again[0].title, again[1].title}), QSet<QString>({"Shopping", "Shopping 2"}));
    }

    void aTitleWithALeadingDotStaysVisible() {
        Note note = fresh(".bashrc tips");
        QVERIFY(m_vault->write(note));
        QCOMPARE(m_vault->loadNotes().size(), 1);
    }

    void aRestoredNoteKeepsItsImages() {
        Note note = fresh("Trip");
        QVERIFY(m_vault->write(note));
        note.content += "\n" + *m_vault->saveImage("png", "png", note);
        QVERIFY(m_vault->write(note));
        QVERIFY(m_vault->trash(note));
        QVERIFY(put(m_dir->filePath("Trip.md"), "taken"));
        QVERIFY(m_vault->restore(note));
        const QString link = note.content.section("](", 1).section(')', 0, 0);
        QVERIFY2(QFile::exists(m_dir->filePath(link)), qPrintable(link));
        QVERIFY(get(m_dir->filePath(note.savedFilename)).contains(link.toUtf8()));
    }

    void lockedNotesAreNeverWritten() {
        QVERIFY(put(m_dir->filePath("Secret.md.age"), "cipher"));
        auto notes = m_vault->loadNotes();
        QVERIFY(notes[0].locked);
        QCOMPARE(notes[0].title, "Secret");
        notes[0].content = "oops";
        QVERIFY(m_vault->write(notes[0]));
        QVERIFY(!m_vault->unseal(notes[0]));
        QCOMPARE(get(m_dir->filePath("Secret.md.age")), "cipher");
        QVERIFY(m_vault->trash(notes[0]));
        QVERIFY(m_vault->restore(notes[0]));
        QCOMPARE(get(m_dir->filePath("Secret.md.age")), "cipher");
    }

    void sealingAndUnsealing() {
        m_vault->crypto.unlocked = [] { return true; };
        m_vault->crypto.encrypt = [](const QString &text) { return std::optional(text.toUtf8().toBase64()); };
        m_vault->crypto.decrypt = [](const QByteArray &data, QString *) {
            return std::optional(QString::fromUtf8(QByteArray::fromBase64(data)));
        };
        Note note = fresh("Private");
        note.tags = {"green"};
        QVERIFY(m_vault->write(note));
        const QString content = note.content;
        QVERIFY(m_vault->seal(note));
        QVERIFY(!QFile::exists(m_dir->filePath("Private.md")));
        QCOMPARE(m_vault->sidecar().notes.value(note.id).tags, QStringList());
        const auto loaded = m_vault->loadNotes();
        QCOMPARE(loaded[0].content, content);
        QCOMPARE(loaded[0].tags, QStringList{"green"});
        QVERIFY(m_vault->unseal(note));
        QCOMPARE(get(m_dir->filePath("Private.md")), content.toUtf8());

        QVERIFY(put(m_dir->filePath("Private.md"), "# Private\n\noutside"));
        note.savedAt = note.savedAt.addSecs(-1);
        QVERIFY(m_vault->seal(note));
        QVERIFY(m_vault->unseal(note));
        QCOMPARE(get(m_dir->filePath("Private.md")), "# Private\n\noutside");
        note.content = content;
        QVERIFY(m_vault->write(note));

        m_vault->crypto.decrypt = [](const QByteArray &, QString *) { return std::optional<QString>(); };
        QVERIFY(!m_vault->seal(note));
        QCOMPARE(get(m_dir->filePath("Private.md")), content.toUtf8());
        QVERIFY(!QFile::exists(m_dir->filePath("Private.md.age")));
    }

private:
    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<Vault> m_vault;
};

QTEST_GUILESS_MAIN(VaultTests)
#include "vault_tests.moc"
