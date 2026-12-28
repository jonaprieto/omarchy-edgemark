#include <QTemporaryDir>
#include <QtTest>

#include "gitsync.h"

namespace {

const QByteArray pem = "-----BEGIN OPENSSH PRIVATE KEY-----\nb3BlbnNzaC1rZXktdjEAAAAA\n";

bool put(const QString &path, const QByteArray &contents) {
    QDir().mkpath(QFileInfo(path).path());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

QByteArray get(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("<missing>");
}

} // namespace

class SyncTests : public QObject {
    Q_OBJECT

private:
    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<GitSync> m_sync;
    QString m_remote, m_work;
    std::atomic<int> m_scored{0};
    double m_credentials = 0;

    QString git(const QString &directory, const QStringList &arguments) {
        const auto result = Shell::run("git", arguments, directory);
        if (!result.ok()) qWarning("git %s: %s", qPrintable(arguments.join(' ')), result.err.constData());
        return result.text();
    }
    QStringList remoteFiles() { return git(m_remote, {"ls-tree", "-r", "--name-only", "HEAD"}).split('\n'); }
    QString path(const QString &name) { return m_dir->filePath(name); }
    void pushFromElsewhere(const QString &file, const QByteArray &contents) {
        const QString other = path("other");
        if (!QFileInfo::exists(other)) git(m_dir->path(), {"clone", "-q", m_remote, other});
        git(other, {"pull", "-q"});
        put(other + "/" + file, contents);
        git(other, {"add", "-A"});
        git(other, {"commit", "-q", "-m", "elsewhere"});
        git(other, {"push", "-q"});
    }
    void open(const QString &root, SyncOptions options = {}) {
        m_sync.reset(new GitSync);
        m_sync->unitMs = 1;
        m_sync->scorer = [this](const QString &) {
            ++m_scored;
            return std::optional(SecretGuard::Scores{m_credentials, 0});
        };
        options.syncGists = !options.account.isEmpty();
        m_sync->configure(root, options);
    }

private slots:
    void initTestCase() {
        static QTemporaryDir home;
        QVERIFY(put(home.filePath("config"), "[user]\nname = Test\nemail = test@example.invalid\n[init]\ndefaultBranch = main\n"));
        qputenv("GIT_CONFIG_GLOBAL", home.filePath("config").toUtf8());
        qputenv("GIT_CONFIG_NOSYSTEM", "1");
    }

    void init() {
        m_scored = 0;
        m_credentials = 0;
        m_dir.reset(new QTemporaryDir);
        m_remote = path("remote.git");
        m_work = path("work");
        git(m_dir->path(), {"init", "-q", "--bare", "-b", "main", m_remote});
        git(m_dir->path(), {"clone", "-q", m_remote, m_work});
        put(m_work + "/note.md", "# Note\n\nhello\n");
        git(m_work, {"add", "-A"});
        git(m_work, {"commit", "-q", "-m", "first"});
        git(m_work, {"push", "-q", "-u", "origin", "HEAD"});
        open(m_work);
    }

    void offWithoutARemote() {
        QTemporaryDir plain;
        open(plain.path());
        QCOMPARE(m_sync->state().kind, SyncState::Off);
        SyncOptions disabled;
        disabled.enabled = false;
        open(m_work, disabled);
        QCOMPARE(m_sync->state().kind, SyncState::Off);
        QSignalSpy finished(m_sync.get(), &GitSync::pullFinished);
        m_sync->pullAll();
        QCOMPARE(finished.count(), 1);
    }

    void editsArePushedAfterAPause() {
        put(m_work + "/two.md", "# Two\n");
        m_sync->noteActivity(m_work + "/two.md");
        QCOMPARE(m_sync->state().kind, SyncState::Pending);
        m_sync->noteActivity(m_work + "/two.md");
        QTRY_COMPARE(m_sync->state().kind, SyncState::Idle);
        QVERIFY(m_sync->state().lastSync.isValid());
        QVERIFY(remoteFiles().contains("two.md"));
        QCOMPARE(git(m_remote, {"rev-list", "--count", "HEAD"}), "2");
    }

    void pullsAreReportedAndThrottled() {
        QSignalSpy finished(m_sync.get(), &GitSync::pullFinished);
        m_sync->pullAll();
        pushFromElsewhere("other.md", "x\n");
        m_sync->pullAll();
        QVERIFY(!QFileInfo::exists(m_work + "/other.md"));
        m_sync->pullAll(true);
        QVERIFY(QFileInfo::exists(m_work + "/other.md"));
        QCOMPARE(finished.takeFirst().first().toBool(), false);
        QCOMPARE(finished.takeFirst().first().toBool(), false);
        QCOMPARE(finished.takeFirst().first().toBool(), true);
    }

    void aRejectedPushPullsAndOwesAReload() {
        m_sync->pullAll();
        pushFromElsewhere("other.md", "x\n");
        put(m_work + "/mine.md", "# Mine\n");
        m_sync->commitAndPush(m_work);
        QVERIFY(remoteFiles().contains("mine.md") && remoteFiles().contains("other.md"));
        QSignalSpy finished(m_sync.get(), &GitSync::pullFinished);
        m_sync->pullAll();
        QCOMPARE(finished.first().first().toBool(), true);
    }

    void aConflictPausesTheRepo() {
        pushFromElsewhere("note.md", "# Note\n\ntheirs\n");
        put(m_work + "/note.md", "# Note\n\nmine\n");
        const QString before = git(m_remote, {"rev-parse", "HEAD"});
        m_sync->pullAll();
        QCOMPARE(m_sync->state().kind, SyncState::Conflict);
        QCOMPARE(m_sync->state().files, QStringList{"note.md"});
        put(m_work + "/later.md", "x\n");
        m_sync->commitAndPush(m_work);
        QCOMPARE(m_sync->state().kind, SyncState::Conflict);
        QCOMPARE(git(m_remote, {"rev-parse", "HEAD"}), before);
    }

    void failuresAreShown() {
        git(m_work, {"remote", "set-url", "origin", "/nonexistent/remote.git"});
        put(m_work + "/q.md", "x\n");
        m_sync->flush();
        QCOMPARE(m_sync->state().kind, SyncState::Error);
        QVERIFY(!m_sync->state().message.isEmpty());
    }

    void localFoldersStayLocal() {
        put(m_work + "/.trash/old.md", "x");
        put(m_work + "/Gists/g/x.md", "x");
        QVERIFY(!GitRepo(m_work).stage());
    }

    void secretsAreHeldBackAndTheRestGoes() {
        put(m_work + "/secret.md", "# Harmless\n");
        m_sync->commitAndPush(m_work);
        m_scored = 0;
        put(m_work + "/secret.md", "# Keys\n\n" + pem);
        put(m_work + "/ok.md", "# Fine\n");
        m_sync->commitAndPush(m_work);
        QVERIFY(remoteFiles().contains("ok.md"));
        QCOMPARE(git(m_remote, {"show", "HEAD:secret.md"}), "# Harmless");
        QCOMPARE(m_sync->state().kind, SyncState::Held);
        QCOMPARE(m_sync->state().files, QStringList{"secret.md"});
        QCOMPARE(m_scored, 1);
        QCOMPARE(git(m_work, {"diff", "--cached", "--name-only"}), "");
        pushFromElsewhere("other.md", "x\n");
        m_sync->pullAll(true);
        QCOMPARE(m_sync->state().kind, SyncState::Held);
        QVERIFY(QFileInfo::exists(m_work + "/other.md"));
        QVERIFY(get(m_work + "/secret.md").contains("PRIVATE KEY"));
    }

    void aHeldFileCanBeAllowed() {
        m_credentials = .9;
        put(m_work + "/pw.md", "my password is hunter2\n");
        m_sync->commitAndPush(m_work);
        m_sync->commitAndPush(m_work);
        QCOMPARE(m_scored, 1);
        QCOMPARE(m_sync->state().kind, SyncState::Held);
        QSignalSpy options(m_sync.get(), &GitSync::optionsChanged);
        m_sync->allowHeld(GitRepo(m_work).path(), "pw.md");
        QCOMPARE(options.count(), 1);
        m_sync->commitAndPush(m_work);
        QVERIFY(remoteFiles().contains("pw.md"));
        QCOMPARE(m_sync->state().kind, SyncState::Idle);
    }

    void encryptedFilesAreNotReviewed() {
        m_credentials = .9;
        put(m_work + "/sealed.md.age", pem);
        m_sync->commitAndPush(m_work);
        QVERIFY(remoteFiles().contains("sealed.md.age"));
        QCOMPARE(m_scored, 0);
        put(path("x.md.age"), "-----BEGIN AGE ENCRYPTED FILE-----\n" + pem);
        QVERIFY(m_sync->checkBeforePublish(path("x.md.age"), false).isEmpty());
        put(path("creds.age"), pem);
        QCOMPARE(m_sync->checkBeforePublish(path("creds.age"), false).size(), 1);
    }

    void rulesKnowRealKeysFromExamples() {
        const QString key = "AKIA" + QString(16, 'A');
        QCOMPARE(SecretGuard::ruleHits("id " + key), QStringList{"AWS access key id"});
        QVERIFY(SecretGuard::ruleHits("id " + key + "EXAMPLE").isEmpty());
        QCOMPARE(SecretGuard::ruleHits("ghp_" + QString(36, 'a')), QStringList{"GitHub token"});
        QVERIFY(SecretGuard::ruleHits("commit 4f1c2a3b0d9e4a7b8c6d").isEmpty());
        QVERIFY(SecretGuard::parseScores(R"({"answers":{"has_credentials":{"noul":0.5},"has_private_data":{"noul":0}}})"));
        QVERIFY(!SecretGuard::parseScores("{}"));
    }

    void connectingMergesUnrelatedNotes() {
        const QString notes = path("notes");
        put(notes + "/local.md", "# Local\n");
        open(notes);
        QCOMPARE(m_sync->connectRemote(m_remote, "main"), "");
        QVERIFY(QFileInfo::exists(notes + "/note.md") && QFileInfo::exists(notes + "/local.md"));
        QCOMPARE(get(notes + "/.gitignore"), ".trash/\n.DS_Store\nGists/\n");
        QVERIFY(!GitRepo(notes).dirty());
        m_sync->commitAndPush(notes);
        QVERIFY(remoteFiles().contains("local.md"));
    }

    void connectingJoinsTheTagsOfBothComputers() {
        auto index = [](const QByteArray &id, const QByteArray &file, const QByteArray &tag) {
            return "{\n  \"folders\" : {\n\n  },\n  \"notes\" : {\n    \"" + id + "\" : {\n      \"createdAt\" : \"2025-01-01T10:00:00Z\",\n      \"modifiedAt\" : \"2025-01-02T10:00:00Z\",\n      \"path\" : \""
                + file + "\",\n      \"savedAt\" : \"2025-01-02T10:00:00Z\",\n      \"tags\" : [\n        \"" + tag + "\"\n      ]\n    }\n  },\n  \"trash\" : {\n\n  },\n  \"version\" : 2\n}";
        };
        pushFromElsewhere(".edgemark/meta.json", index("AAAA", "note.md", "red"));
        const QString notes = path("notes with 'quotes'");
        put(notes + "/local.md", "# Local\n");
        put(notes + "/.edgemark/meta.json", index("BBBB", "local.md", "green"));
        git(notes, {"init", "-q", "-b", "main"});
        git(notes, {"add", "-A"});
        git(notes, {"commit", "-q", "-m", "an earlier attempt"});
        put(notes + "/.edgemark/meta.json", index("BBBB", "local.md", "blue"));
        put(notes + "/later.md", "# Later\n");
        open(notes);
        QCOMPARE(m_sync->connectRemote(m_remote, "main"), "");
        const QByteArray joined = get(notes + "/.edgemark/meta.json");
        QVERIFY2(joined.contains("AAAA") && joined.contains("red") && joined.contains("BBBB") && joined.contains("blue") && !joined.contains("green"), joined);
        QVERIFY(!GitRepo(notes).dirty());

        pushFromElsewhere(".edgemark/meta.json", QByteArray(get(path("other") + "/.edgemark/meta.json")).replace("red", "purple").replace("2025-01-02T10", "2025-01-03T10"));
        put(notes + "/.edgemark/meta.json", QByteArray(joined).replace("blue", "gray").replace("red", "orange"));
        m_sync->syncNow();
        QCOMPARE(m_sync->state().kind, SyncState::Idle);
        const QByteArray after = get(notes + "/.edgemark/meta.json");
        QVERIFY2(after.contains("purple") && after.contains("gray") && !after.contains("orange"), after);
        QCOMPARE(git(m_remote, {"show", "HEAD:.edgemark/meta.json"}).toUtf8(), after);
    }

    void aFailedSecretsCheckStopsThePush() {
        const QByteArray real = QStandardPaths::findExecutable("git").toUtf8(), search = qgetenv("PATH");
        put(path("bin/git"), "#!/bin/sh\ncase \" $* \" in *\" -U0 \"*) echo 'fatal: broken' >&2; exit 128;; esac\nexec " + real + " \"$@\"\n");
        QVERIFY(QFile::setPermissions(path("bin/git"), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        put(m_work + "/secret.md", pem);
        {
            const auto back = qScopeGuard([&] { qputenv("PATH", search); });
            qputenv("PATH", path("bin").toUtf8() + ":" + search);
            m_sync->commitAndPush(m_work);
            QCOMPARE(m_sync->state().kind, SyncState::Error);
            QCOMPARE(m_sync->state().message, "fatal: broken");
            m_sync->pullAll(true);
        }
        QVERIFY(!remoteFiles().contains("secret.md"));
        m_sync->commitAndPush(m_work);
        QCOMPARE(m_sync->state().kind, SyncState::Held);
        QVERIFY(!remoteFiles().contains("secret.md"));
    }

    void notesGitCallsBinaryAreCheckedToo() {
        QStringEncoder wide(QStringEncoder::Utf16, QStringEncoder::Flag::WriteBom);
        const QByteArray data = wide(QString::fromUtf8(pem));
        put(m_work + "/wide.md", data);
        put(m_work + "/picture.png", QByteArray("\x89PNG\0\0", 6) + pem);
        m_sync->commitAndPush(m_work);
        QCOMPARE(m_sync->state().kind, SyncState::Held);
        QCOMPARE(m_sync->state().files, QStringList{"wide.md"});
        QVERIFY(!remoteFiles().contains("wide.md") && remoteFiles().contains("picture.png"));
        QCOMPARE(m_sync->checkBeforePublish(m_work + "/wide.md", false).size(), 1);
    }

    void aFailedConnectionIsUndone() {
        const QString notes = path("notes");
        put(notes + "/note.md", "# Note\n\nmine\n");
        git(notes, {"init", "-q", "-b", "local"});
        open(notes);
        QCOMPARE(m_sync->connectRemote(m_remote, "main"), "Conflict: note.md");
        QVERIFY(!GitRepo(notes).hasOrigin());
        QVERIFY(!GitRepo(notes).rebasing());
        QCOMPARE(GitRepo(notes).branch(), "local");
        QCOMPARE(get(notes + "/note.md"), "# Note\n\nmine\n");
    }

    void theFirstImportIsGuardedToo() {
        const QString notes = path("notes"), empty = path("empty.git");
        git(m_dir->path(), {"init", "-q", "--bare", "-b", "main", empty});
        put(notes + "/secret.md", pem);
        put(notes + "/ok.md", "# Fine\n");
        open(notes);
        QCOMPARE(m_sync->connectRemote(empty, {}), "");
        m_sync->commitAndPush(notes);
        QCOMPARE(git(empty, {"ls-tree", "-r", "--name-only", "HEAD"}).split('\n'), (QStringList{".gitignore", "ok.md"}));
        QCOMPARE(m_sync->state().kind, SyncState::Held);
    }

    void gistsAreClonedPushedAndHidden() {
        SyncOptions options;
        options.account = "tester";
        open(m_work, options);
        const QString bare = path("gist.git"), seed = path("seed");
        git(m_dir->path(), {"init", "-q", "--bare", "-b", "main", bare});
        put(seed + "/run.py", "print(1)\n");
        git(seed, {"init", "-q"});
        git(seed, {"add", "-A"});
        git(seed, {"commit", "-q", "-m", "seed", "--date=2025-01-01T00:00:00Z"});
        git(seed, {"push", "-q", bare, "HEAD:main"});
        QList<Gists::Gist> listed{{"abc123", "My tools!", {"run.py"}}};
        QStringList discarded;
        m_sync->gists.list = [&](const QString &) { return Gists::Outcome<QList<Gists::Gist>>{listed, {}}; };
        m_sync->gists.cloneUrl = [&](const QString &, const QString &) { return bare; };
        m_sync->gists.discard = [&](const QString &directory) { discarded << directory; return QDir(directory).removeRecursively(); };

        QCOMPARE(m_sync->updateGists(), 1);
        QCOMPARE(m_sync->knownGists().value("abc123").description, "My tools!");
        const QString clone = GitRepo(m_work + "/Gists/My-tools").path();
        QVERIFY(QFileInfo::exists(clone + "/run.py"));
        QCOMPARE(m_sync->repoContaining(clone + "/run.py"), clone);
        put(clone + "/run.py", "print(2)\n");
        m_sync->pushNow(clone + "/run.py");
        QCOMPARE(git(bare, {"show", "HEAD:run.py"}), "print(2)");

        git(clone, {"remote", "set-url", "origin", "https://tester@gist.github.com/abc123.git"});
        QCOMPARE(m_sync->gistUrl(clone + "/run.py"), "https://gist.github.com/tester/abc123");
        QCOMPARE(m_sync->hideGist(clone), "");
        QCOMPARE(discarded, QStringList{clone});
        QVERIFY(m_sync->options().hiddenGists.contains("abc123"));
        QCOMPARE(m_sync->updateGists(), 0);
        QVERIFY(!QFileInfo::exists(clone));
        QVERIFY(!m_sync->hideGist(m_work).isEmpty());
        m_sync->gists.list = [](const QString &) { return Gists::Outcome<QList<Gists::Gist>>{{}, "offline"}; };
        QCOMPARE(m_sync->updateGists(), -1);
    }

    void gitSignsInWithTheChosenGhAccount() {
        put(path("bin/gh"), "#!/bin/sh\ntest \"$1 $2 $3 $4 $5\" = 'auth token --hostname github.com --user' && echo \"token-$6\"\n");
        QVERIFY(QFile::setPermissions(path("bin/gh"), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        const QMap<QString, QString> environment{{"PATH", path("bin") + ":" + qEnvironmentVariable("PATH")}, {"GIT_CONFIG_GLOBAL", "/dev/null"}, {"GIT_CONFIG_NOSYSTEM", "1"}};
        auto fill = [&](const QString &url) {
            return Shell::run("git", GitRepo::credentials() + QStringList{"credential", "fill"}, {}, 10000, environment, ("url=" + url + "\n\n").toUtf8());
        };
        for (const QString host : {"github.com", "gist.github.com"}) {
            const auto chosen = fill("https://ana@" + host + "/x.git");
            QVERIFY2(chosen.ok(), chosen.err.constData());
            QVERIFY(chosen.text().contains("username=ana\npassword=token-ana"));
        }
        QVERIFY(fill("https://github.com/x.git").text().contains("username=x-access-token\npassword=token-"));
        QVERIFY(!fill("https://ana@example.com/x.git").ok());
    }

    void gistNames() {
        QCOMPARE(Gists::directoryName("../../etc/passwd", "ab"), "etc-passwd");
        QCOMPARE(Gists::directoryName("  ", "ab12"), "ab12");
        QCOMPARE(Gists::directoryName("", "../x"), "gist");
        QCOMPARE(Gists::idFromOrigin("git@gist.github.com:ab12.git"), "ab12");
        QCOMPARE(Gists::idFromOrigin("https://evil.example/gist.github.com/ab12.git"), "");
        QCOMPARE(Gists::loginFromOrigin("https://me@gist.github.com/ab12.git"), "me");
        QCOMPARE(Gists::accountsIn("  \x1b[32m✓\x1b[0m Logged in to github.com account ana (keyring)\r\n"), QStringList{"ana"});
    }

    void historyFollowsRenames() {
        put(m_work + "/note.md", "# Note\n\nsecond\n");
        m_sync->commitAndPush(m_work);
        git(m_work, {"mv", "note.md", "Café note.md"});
        m_sync->commitAndPush(m_work);
        const GitRepo repo(m_work);
        const auto versions = repo.history("Café note.md");
        QCOMPARE(versions.size(), 3);
        QCOMPARE(versions[0].path, "Café note.md");
        QCOMPARE(versions[2].path, "note.md");
        QCOMPARE(*repo.contentAt(versions[2]), "# Note\n\nhello\n");
        QVERIFY(repo.history("missing.md").isEmpty());
    }

    void commandsStopAtTheirTimeout() {
        QElapsedTimer timer;
        timer.start();
        const auto result = Shell::run("sleep", {"20"}, {}, 200);
        QVERIFY(!result.ok() && result.errorLine().contains("timed out"));
        QVERIFY(timer.elapsed() < 5000);
        QCOMPARE(Shell::run("no-such-tool-here", {}).status, 127);
    }
};

QTEST_GUILESS_MAIN(SyncTests)
#include "sync_tests.moc"
