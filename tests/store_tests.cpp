#include <QTemporaryDir>
#include <QtTest>

#include "store.h"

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

class FakeKeyring : public Keyring {
public:
    std::optional<QString> read(const QString &name, QString *) override {
        QMutexLocker lock(&m_mutex);
        return m_values.contains(name) ? std::optional(m_values.value(name)) : std::nullopt;
    }
    bool write(const QString &name, const QString &, const QString &secret, QString *) override {
        QMutexLocker lock(&m_mutex);
        m_values[name] = secret;
        return true;
    }
    bool remove(const QString &name) override {
        QMutexLocker lock(&m_mutex);
        return m_values.remove(name) > 0;
    }

private:
    QMutex m_mutex;
    QHash<QString, QString> m_values;
};

} // namespace

class StoreTests : public QObject {
    Q_OBJECT

private:
    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<Settings> m_settings;
    FakeKeyring m_keyring;
    std::unique_ptr<Store> m_store;

    QString path(const QString &name) { return m_dir->filePath("notes/" + name); }
    QStringList titles() {
        QStringList list;
        for (const auto &row : m_store->rows()->rows()) list << row["title"].toString();
        return list;
    }
    QString key(const QString &title) {
        for (const auto &row : m_store->rows()->rows())
            if (row["title"] == title) return row["key"].toString();
        return {};
    }
    void putOutside(const QString &name, const QByteArray &text) {
        const QDateTime later = QFileInfo(path(name)).lastModified().addMSecs(500);
        QVERIFY(put(path(name), text));
        QFile file(path(name));
        QVERIFY(file.open(QIODevice::ReadWrite) && file.setFileTime(later, QFileDevice::FileModificationTime));
    }
    QString id(const QString &title) { return key(title).section(':', 1); }

private slots:
    void init() {
        static QTemporaryDir home;
        put(home.filePath("config"), "[user]\nname = Test\nemail = test@example.invalid\n[init]\ndefaultBranch = main\n");
        qputenv("GIT_CONFIG_GLOBAL", home.filePath("config").toUtf8());
        m_store.reset();
        m_dir.reset(new QTemporaryDir);
        m_settings.reset(new Settings(m_dir->filePath("settings.ini")));
        m_settings->set("sortBy", "name");
        m_settings->set("sortAscending", true);
        m_store.reset(new Store(m_settings.get(), &m_keyring));
        m_store->openRoot(m_dir->filePath("notes"));
    }
    void cleanup() { m_store.reset(); }

    void writingANote() {
        const QString first = m_store->createNote({});
        const QString second = m_store->createNote({});
        QCOMPARE(titles(), (QStringList{"Untitled", "Untitled 2"}));
        m_store->openNote(first);
        QCOMPARE(m_store->page(), "note");
        m_store->edit(first, "# Plans\n\nbody");
        QCOMPARE(m_store->note()["title"].toString(), "Plans");
        QCOMPARE(get(path("Untitled.md")), "# Untitled\n\n");
        QTRY_COMPARE_WITH_TIMEOUT(get(path("Plans.md")), "# Plans\n\nbody", 3000);
        QVERIFY(!QFile::exists(path("Untitled.md")));
        m_store->step(1);
        QCOMPARE(m_store->note()["id"].toString(), second);
        m_store->goBack();
        QCOMPARE(m_store->page(), "home");
    }

    void renamingAndNames() {
        m_store->createNote({}, "# One\n\nx");
        m_store->createNote({}, "# Two\n\nx");
        QVERIFY(m_store->nameTaken(key("One"), "two"));
        QVERIFY(!m_store->rename(key("One"), "Two"));
        QVERIFY(m_store->rename(key("One"), "Three"));
        QCOMPARE(get(path("Three.md")), "# Three\n\nx");
        QVERIFY(m_store->createFolder({}, "Work"));
        QVERIFY(!m_store->createFolder({}, "work"));
        QVERIFY(!m_store->createFolder({}, ".git"));
        m_store->moveTo({key("Three")}, "Work");
        QVERIFY(m_store->rename("folder:Work", "Job"));
        QVERIFY(QFile::exists(path("Job/Three.md")));
    }

    void movesAskBeforeReplacing() {
        m_store->createFolder({}, "Work");
        m_store->createNote("Work", "# Same\n\nold");
        m_store->createNote({}, "# Same\n\nnew");
        m_store->moveTo({key("Same")}, "Work");
        QCOMPARE(m_store->conflict()["name"].toString(), "Same");
        QCOMPARE(get(path("Work/Same.md")), "# Same\n\nold");
        m_store->resolveConflict("both", false);
        QVERIFY(m_store->conflict().isEmpty());
        QCOMPARE(get(path("Work/Same-2.md")), "# Same 2\n\nnew");
        m_store->createNote({}, "# Same\n\nthird");
        m_store->moveTo({key("Same")}, "Work");
        m_store->resolveConflict("replace", false);
        QCOMPARE(get(path("Work/Same.md")), "# Same\n\nthird");
        QCOMPARE(m_store->trash()->count(), 1);
    }

    void selectingWithMouseAndKeys() {
        for (const char *name : {"# A", "# B", "# C"}) m_store->createNote({}, name);
        m_store->click(key("A"), Qt::ControlModifier, false);
        QVERIFY(m_store->selecting());
        m_store->click(key("C"), Qt::ShiftModifier, false);
        QCOMPARE(m_store->selectionCount(), 3);
        m_store->click(key("B"), 0, false);
        QCOMPARE(m_store->selectionCount(), 2);
        QCOMPARE(m_store->page(), "home");
        m_store->toggleTag("red", {key("A"), key("B")});
        QCOMPARE(m_store->tagState("red", {key("A"), key("C")}), "mixed");
        QCOMPARE(m_store->usedTags(), QStringList{"red"});
        m_store->clearSelection();
        QVERIFY(m_store->moveCursor(1, false));
        QVERIFY(m_store->moveCursor(1, true));
        QCOMPARE(m_store->selectedPaths(), path("A.md") + "\n" + path("B.md"));
        m_store->clearSelection();
        m_store->click(key("B"), 0, false);
        QCOMPARE(m_store->note()["title"].toString(), "B");
    }

    void trashComesBack() {
        m_store->createFolder({}, "Work");
        m_store->createNote("Work", "# In\n");
        m_store->createNote({}, "# Out\n");
        m_store->trashItems({key("Out"), "folder:Work"});
        QVERIFY(titles().isEmpty());
        QCOMPARE(m_store->trash()->count(), 2);
        for (const QString &item : m_store->trash()->keys()) m_store->restore(item);
        QCOMPARE(titles(), (QStringList{"Work", "Out"}));
        m_store->trashItems({key("Out")});
        m_store->emptyTrash();
        QCOMPARE(m_store->trash()->count(), 0);
        QVERIFY(!QFile::exists(path("Out.md")));
    }

    void changesFromOutside() {
        const QString note = m_store->createNote({}, "# Shared\n\na");
        m_store->openNote(note);
        QSignalSpy reloads(m_store.get(), &Store::editorReload);
        QFile file(path("Shared.md"));
        auto writeLater = [&](const QByteArray &text) {
            put(path("Shared.md"), text);
            QVERIFY(file.open(QIODevice::ReadWrite));
            file.setFileTime(QDateTime::currentDateTime().addSecs(30), QFileDevice::FileModificationTime);
            file.close();
        };
        writeLater("# Shared\n\nb");
        m_store->shown();
        QCOMPARE(reloads.takeLast().first().toString(), "# Shared\n\nb");
        m_store->edit(note, "# Shared\n\nmine");
        QVERIFY(file.open(QIODevice::ReadWrite));
        file.setFileTime(QDateTime::currentDateTime().addSecs(90), QFileDevice::FileModificationTime);
        file.close();
        m_store->save();
        QVERIFY(m_store->changedOutside());
        QCOMPARE(get(path("Shared.md")), "# Shared\n\nb");
        m_store->resolveOutsideChange(true);
        QCOMPARE(get(path("Shared.md")), "# Shared\n\nmine");
        put(path("Fresh.md"), "# Fresh\n");
        m_store->shown();
        QVERIFY(titles().contains("Fresh"));
    }

    void anEditAfterLoadingAnOutsideChangeIsSaved() {
        m_store->createNote({}, "# Known\n\na");
        put(path("Known.md"), "# Known\n\nb");
        put(path("Header.md"), "---\nid: 6058B213-5616-4D8C-A6CE-ADB4CEE9FDBD\nmodified: 2020-01-02T10:00:00Z\n---\n\n# Header\n\nb");
        for (const QString name : {"Known.md", "Header.md"}) {
            QFile file(path(name));
            QVERIFY(file.open(QIODevice::ReadWrite));
            QVERIFY(file.setFileTime(QDateTime::currentDateTime().addSecs(30), QFileDevice::FileModificationTime));
        }
        m_store->reload();
        for (const QString title : {"Known", "Header"}) {
            m_store->edit(id(title), "# " + title + "\n\nmine");
            m_store->save();
            QVERIFY2(!m_store->changedOutside(), qPrintable(title));
            QCOMPARE(get(path(title + ".md")), "# " + title.toUtf8() + "\n\nmine");
        }
    }

    void renamingChangesOnlyTheTitleLine() {
        const QString note = m_store->createNote({}, "Shopping\n\n# Monday\nmilk");
        QVERIFY(m_store->rename("note:" + note, "Groceries"));
        QCOMPARE(get(path("Groceries.md")), "# Groceries\n\nShopping\n\n# Monday\nmilk");
        m_store->reload();
        QCOMPARE(titles(), QStringList{"Groceries"});
    }

    void aCutImageSurvivesUntilTheNoteIsLeft() {
        const QString note = m_store->createNote({}, "# Pic\n");
        m_store->openNote(note);
        const QString link = m_store->saveImage("png", "png"), file = path(link.section("](", 1).section(')', 0, 0));
        m_store->edit(note, "# Pic\n" + link);
        m_store->save();
        m_store->edit(note, "# Pic\n");
        m_store->save();
        QVERIFY(QFile::exists(file));
        m_store->goBack();
        QVERIFY(!QFile::exists(file));
    }

    void quittingKeepsBothSidesOfAnOutsideChange() {
        const QString note = m_store->createNote({}, "# Shared\n\na");
        m_store->edit(note, "# Shared\n\nmine");
        putOutside("Shared.md", "# Shared\n\ntheirs");
        m_store->quit();
        QCOMPARE(get(path("Shared.md")), "# Shared\n\ntheirs");
        QCOMPARE(get(path("Shared-2.md")), "# Shared 2\n\nmine");
    }

    void movingWaitsForTheAnswerAboutAnOutsideChange() {
        m_store->createFolder({}, "Work");
        const QString note = m_store->createNote({}, "# Shared\n\na");
        m_store->edit(note, "# Shared\n\nmine");
        putOutside("Shared.md", "# Shared\n\ntheirs");
        m_store->moveTo({"note:" + note}, "Work");
        QVERIFY(m_store->changedOutside());
        QVERIFY(!m_store->rename("note:" + note, "Other"));
        QCOMPARE(m_store->contentOf(note), "# Shared\n\nmine");
        QCOMPARE(get(path("Shared.md")), "# Shared\n\ntheirs");
        m_store->resolveOutsideChange(true);
        m_store->moveTo({"note:" + note}, "Work");
        QCOMPARE(get(path("Work/Shared.md")), "# Shared\n\nmine");
    }

    void trashingKeepsAnOutsideChange() {
        const QString note = m_store->createNote({}, "# Shared\n\na");
        putOutside("Shared.md", "# Shared\n\ntheirs");
        m_store->trashItems({"note:" + note});
        QCOMPARE(get(path(".trash/" + note + "_Shared.md")), "# Shared\n\ntheirs");
    }

    void savingOneNoteDoesNotHideAChangeInAnother() {
        const QString first = m_store->createNote({}, "# One\n");
        const QString second = m_store->createNote({}, "# Two\n");
        putOutside("Two.md", "# Two\n\noutside");
        m_store->edit(first, "# One\n\nmine");
        m_store->save();
        m_store->shown();
        QCOMPARE(m_store->contentOf(second), "# Two\n\noutside");
    }

    void aFolderIsNotReplacedByOneInsideIt() {
        m_store->createFolder({}, "Work");
        m_store->createFolder("Work", "Work");
        m_store->createNote("Work/Work", "# Deep\n");
        m_store->moveTo({"folder:Work/Work"}, {});
        m_store->resolveConflict("replace", false);
        QCOMPARE(get(path("Work 2/Deep.md")), "# Deep\n");
        QCOMPARE(m_store->trash()->count(), 0);
    }

    void searchingAndTodos() {
        m_store->createNote({}, "# Alpha\n\n- [ ] call <Bob> due:2020-01-01\n- [ ] later");
        m_store->createNote({}, "# Bobsled\n");
        m_store->search("bob");
        QStringList sections;
        for (const auto &row : m_store->results()->rows()) sections << row["section"].toString();
        QCOMPARE(sections, (QStringList{"titles", "content", "content"}));
        const auto alpha = std::find_if(m_store->results()->rows().begin(), m_store->results()->rows().end(), [](const QVariantMap &row) { return row["title"] == "Alpha"; });
        QVERIFY((*alpha)["detail"].toString().contains("&lt;<b>Bob</b>&gt;"));
        QCOMPARE(m_store->todos()->count(), 2);
        const auto first = m_store->todos()->get(0);
        QCOMPARE(first["group"].toString(), "overdue");
        m_store->tick(first["path"].toString(), first["line"].toInt());
        QCOMPARE(m_store->todos()->count(), 1);
        QVERIFY(get(path("Alpha.md")).contains("- [x] call <Bob>"));
    }

    void encryptingLockingAndOpening() {
        const QString note = m_store->createNote({}, "# Private\n\nsecret words");
        QSignalSpy needed(m_store.get(), &Store::encryptionNeeded);
        m_store->encrypt(note);
        QCOMPARE(needed.count(), 1);
        QSignalSpy saved(m_store.get(), &Store::keySaved);
        const QString recovery = m_store->generateKey();
        m_store->useKey(recovery);
        QTRY_COMPARE(saved.count(), 1);
        QCOMPARE(saved.first().first().toString(), "");
        m_store->encrypt(note);
        QVERIFY(get(path("Private.md.age")).startsWith("-----BEGIN AGE"));
        QVERIFY(!QFile::exists(path("Private.md")));
        m_store->openNote(note);
        QCOMPARE(m_store->note()["content"].toString(), "# Private\n\nsecret words");
        m_store->edit(note, "# Private\n\nmore");
        m_store->goBack();
        QVERIFY(!m_store->unlocked());
        QCOMPARE(m_store->contentOf(note), "");
        m_store->openNote(note);
        QVERIFY(m_store->note()["locked"].toBool());
        m_store->unlock();
        QTRY_VERIFY(m_store->unlocked());
        QCOMPARE(m_store->note()["content"].toString(), "# Private\n\nmore");
        m_store->decryptForever(note);
        QCOMPARE(get(path("Private.md")), "# Private\n\nmore");
        QVERIFY(m_store->replacesKey(m_store->generateKey()));
        QVERIFY(!m_store->replacesKey(recovery));
    }

    void versionsShowChangesAndComeBack() {
        const QString note = m_store->createNote({}, "# V\n\none\ntwo\nthree");
        const GitRepo repo(m_dir->filePath("notes"));
        repo.git({"init", "-q"});
        repo.git({"add", "-A"});
        repo.commit("first");
        m_store->openNote(note);
        m_store->edit(note, "# V\n\none\n2\nthree\nfour");
        m_store->save();
        repo.git({"add", "-A"});
        repo.commit("second");
        m_store->loadHistory();
        QTRY_COMPARE(m_store->versions()->count(), 2);
        QSignalSpy shown(m_store.get(), &Store::versionShown);
        m_store->showVersion(0);
        QTRY_COMPARE(shown.count(), 1);
        QStringList lines;
        for (const QVariant &line : shown.first()[1].toList()) lines << line.toMap()["type"].toString().left(1) + line.toMap()["text"].toString();
        QCOMPARE(lines, (QStringList{"s# V", "s", "sone", "rtwo", "a2", "sthree", "afour"}));
        m_store->restoreVersion(1);
        QTRY_COMPARE(get(path("V.md")), "# V\n\none\ntwo\nthree");
        QTRY_VERIFY(!m_store->busy());
    }

    void syncingFromTheStore() {
        const QString remote = m_dir->filePath("remote.git"), folder = m_dir->filePath("notes");
        Shell::run("git", {"init", "-q", "--bare", "-b", "main", remote});
        const GitRepo repo(folder);
        m_store->createNote({}, "# Mine\n");
        repo.git({"init", "-q"});
        repo.git({"remote", "add", "origin", remote});
        m_settings->set("guardEnabled", false);
        m_settings->set("syncGists", false);
        m_settings->set("syncEnabled", true);
        m_store->openRoot(folder);
        QTRY_VERIFY(m_store->sync()["active"].toBool());
        m_store->syncNow();
        QTRY_VERIFY(!m_store->busy());
        QCOMPARE(m_store->sync()["state"].toString(), "idle");
        QVERIFY(Shell::run("git", {"ls-tree", "--name-only", "HEAD"}, remote).text().contains("Mine.md"));
        const QString other = m_dir->filePath("other");
        Shell::run("git", {"clone", "-q", remote, other});
        put(other + "/Theirs.md", "# Theirs\n");
        GitRepo(other).git({"add", "-A"});
        GitRepo(other).commit("x");
        GitRepo(other).push(60000);
        m_store->syncNow();
        QTRY_VERIFY(titles().contains("Theirs"));
        QTRY_VERIFY(!m_store->busy());
        QCOMPARE(m_store->rows()->count(), 2);
    }

    void publishingShowsTheNoteInGists() {
        const QString remote = m_dir->filePath("remote.git"), gist = m_dir->filePath("gist.git"), folder = m_dir->filePath("notes");
        for (const QString &bare : {remote, gist}) Shell::run("git", {"init", "-q", "--bare", "-b", "main", bare});
        const QString kept = m_store->createNote({}, "# Kept\n\nx"), lost = m_store->createNote({}, "# Lost\n\nx");
        const GitRepo repo(folder);
        repo.git({"init", "-q"});
        repo.git({"remote", "add", "origin", remote});
        m_settings->set("guardEnabled", false);
        m_settings->set("syncAccount", "tester");
        m_settings->set("syncEnabled", true);
        auto *sync = m_store->gitSync();
        std::function<void()> whilePublishing = [] {};
        sync->gists.list = [](const QString &) { return Gists::Outcome<QList<Gists::Gist>>{QList<Gists::Gist>{}, {}}; };
        sync->gists.cloneUrl = [&](const QString &, const QString &) { return gist; };
        sync->gists.create = [&](const QString &, const QString &file, const QString &, bool) {
            const QString seed = m_dir->filePath("seed-" + QFileInfo(file).baseName());
            Shell::run("git", {"clone", "-q", gist, seed});
            QFile::copy(file, seed + "/" + QFileInfo(file).fileName());
            GitRepo(seed).stage();
            GitRepo(seed).commit("seed");
            GitRepo(seed).push(60000);
            QMetaObject::invokeMethod(m_store.get(), [&] { whilePublishing(); }, Qt::BlockingQueuedConnection);
            return Gists::Outcome<QString>{"abc" + QString::number(file.size()), {}};
        };
        m_store->openRoot(folder);
        QTRY_VERIFY(m_store->sync()["active"].toBool());
        QSignalSpy published(m_store.get(), &Store::published), toasts(m_store.get(), &Store::toast);
        m_store->publish(kept, false);
        QTRY_COMPARE_WITH_TIMEOUT(published.size(), 1, 20000);
        QCOMPARE(m_store->folder(), "Gists");
        QVERIFY(m_store->selection().contains("note:" + kept));
        QVERIFY(QFile::exists(folder + "/Gists/Kept/Kept.md"));
        QTRY_VERIFY(!m_store->busy());

        whilePublishing = [&] { m_store->trashItems({"note:" + lost}); };
        m_store->publish(lost, false);
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(folder + "/Gists/Lost/Lost.md"), 20000);
        QTRY_VERIFY(!m_store->busy());
        QCOMPARE(published.size(), 1);
        QVERIFY(toasts.last().at(1).toBool());
        QVERIFY(!GitRepo(folder + "/Gists/Lost").dirty());
    }

    void remindersRing() {
        const QString note = m_store->createNote({}, "# Call\n\n**Bob** today");
        QSignalSpy due(m_store.get(), &Store::reminderDue);
        m_store->remind(note, "in1h");
        QVERIFY(m_store->hasReminder(note));
        m_store->checkReminders();
        QCOMPARE(due.count(), 0);
        m_store->checkReminders(QDateTime::currentDateTime().addSecs(3700));
        QCOMPARE(due.takeFirst(), (QVariantList{note, "Call", "Bob today"}));
        QVERIFY(!m_store->hasReminder(note));
        m_store->remind(note, "everyWeekday");
        m_store->checkReminders(QDateTime::currentDateTime().addDays(4));
        QCOMPARE(due.count(), 1);
        QVERIFY(m_store->hasReminder(note));
        m_store->trashItems({key("Call")});
        QVERIFY(!m_store->hasReminder(note));
    }

    void theKeyCanLiveInProtonPass() {
        const QString bin = m_dir->filePath("bin"), vault = m_dir->filePath("pass");
        QDir().mkpath(bin);
        QDir().mkpath(vault);
        put(bin + "/pass-cli", "#!/bin/sh\ncd '" + vault.toUtf8() + "'\n"
            "echo \"$*\" >> calls\n"
            "[ -e in ] || { echo \"Error: This operation requires an authenticated client\" >&2; exit 1; }\n"
            "case \"$1 $2\" in\n"
            "  \"info \") exit 0 ;;\n"
            "  \"item view\") cat \"$4 $6\" 2>/dev/null || { echo \"Error: no such item\" >&2; exit 1; } ;;\n"
            "  \"item create\") cat > \"$5 $(date +%N)\"; f=$(ls | grep \"^$5 [0-9]*$\"); t=$(sed 's/.*\"title\":\"\\([^\"]*\\)\".*/\\1/' \"$f\"); mv \"$f\" \"$5 $t\" ;;\n"
            "esac\n"
            "\n");
        QFile::setPermissions(bin + "/pass-cli", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        const QByteArray path = qgetenv("PATH");
        const auto back = qScopeGuard([&] { qputenv("PATH", path); });
        qputenv("PATH", bin.toUtf8() + ":" + path);
        QVERIFY(m_store->passAvailable());
        QSignalSpy saved(m_store.get(), &Store::keySaved), found(m_store.get(), &Store::passKeyFound);
        const QString secret = m_store->generateKey();
        m_store->useKey(secret, "protonPass", "Personal", "Notes key");
        QTRY_COMPARE(saved.count(), 1);
        QVERIFY(saved.takeFirst().first().toString().contains("pass-cli login"));
        QCOMPARE(m_settings->value("keyStore").toString(), "keyring");
        put(vault + "/in", "");
        m_store->useKey(secret, "protonPass", "Personal", "Notes key");
        QTRY_COMPARE(saved.count(), 1);
        QCOMPARE(saved.takeFirst().first().toString(), "");
        QCOMPARE(m_settings->value("keyStore").toString(), "protonPass");
        QVERIFY(!get(vault + "/calls").contains("AGE-SECRET"));
        QVERIFY(!get(m_settings->value("notesFolder").toString() + "/../settings.ini").contains("AGE-SECRET"));
        m_store->lock();
        m_store->unlock();
        QTRY_VERIFY(m_store->unlocked());
        m_store->findPassKey("Personal", "Notes key");
        QTRY_COMPARE(found.count(), 1);
        QCOMPARE(found.takeFirst(), (QVariantList{secret, ""}));
        m_store->useKey(m_store->generateKey(), "protonPass", "Personal", "Notes key");
        QTRY_COMPARE(saved.count(), 1);
        QVERIFY(saved.first().first().toString().contains("another name"));
        QVERIFY(get(vault + "/Personal Notes key").contains(secret.toUtf8()));
    }

    void anUnreadableIndexStopsWriting() {
        put(path(".edgemark/meta.json"), "{broken");
        m_store->openRoot(m_dir->filePath("notes"));
        QVERIFY(!m_store->problem().isEmpty());
        QVERIFY(m_store->createNote({}).isEmpty());
        QCOMPARE(get(path(".edgemark/meta.json")), "{broken");
    }
};

QTEST_GUILESS_MAIN(StoreTests)
#include "store_tests.moc"
