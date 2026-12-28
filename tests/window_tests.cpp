#include <QClipboard>
#include <QDir>
#include <QQuickItem>
#include <QQuickStyle>
#include <QTemporaryDir>
#include <QTextDocument>
#include <QtTest>

#include "app.h"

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

QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name && child->isVisible()) return child;
        if (auto *found = item(child, name)) return found;
    }
    return nullptr;
}

class NoKeyring : public Keyring {
public:
    std::optional<QString> read(const QString &name, QString *) override { return values.contains(name) ? std::optional(values[name]) : std::nullopt; }
    bool write(const QString &name, const QString &, const QString &secret, QString *) override { return values[name] = secret, true; }
    bool remove(const QString &name) override { return values.remove(name) > 0; }
    QHash<QString, QString> values;
};

class FakePicker : public FilePicker {
public:
    void chooseFolder(const QString &, const Done &done) override { done(answer); }
    void saveFile(const QString &, const QString &, const QString &name, const Done &done) override {
        suggested = name;
        done(answer);
    }
    QUrl answer;
    QString suggested;
};

} // namespace

class WindowTests : public QObject {
    Q_OBJECT

private:
    struct World {
        QTemporaryDir dir;
        Translator translator{dir.path() + "/language"};
        Theme theme{dir.path(), nullptr, "/nonexistent", dir.path() + "/none"};
        Settings settings{dir.path() + "/settings.ini"};
        NoKeyring keyring;
        FakePicker picker;
        std::unique_ptr<App> app;
        QStringList warnings;

        QString path(const QString &name) { return dir.filePath("notes/" + name); }
        QQuickWindow *window() { return app->window(); }
        QQuickItem *find(const QString &name) {
            if (auto *found = item(window()->contentItem(), name)) return found;
            return item(window()->contentItem()->parentItem() ? window()->contentItem()->parentItem() : window()->contentItem(), name);
        }
        void press(int key, Qt::KeyboardModifiers modifiers = {}) { QTest::keyClick(window(), Qt::Key(key), modifiers); }
        void type(const QString &text) {
            for (const QChar c : text) QTest::keyClick(window(), c.toLatin1());
        }
        void click(const QString &name) {
            auto *target = find(name);
            QVERIFY2(target, qPrintable(name));
            QTest::mouseClick(window(), Qt::LeftButton, {}, target->mapToScene(QPointF(target->width() / 2, target->height() / 2)).toPoint());
        }
        QObject *named(const char *name) { return window()->findChild<QObject *>(name); }
        void start(const QStringList &files = {}) {
            for (int i = 0; i + 1 < files.size(); i += 2) QVERIFY(put(path(files[i]), files[i + 1].toUtf8()));
            QDir().mkpath(path("."));
            settings.set("notesFolder", dir.filePath("notes"));
            QCoreApplication::installTranslator(&translator);
            app = std::make_unique<App>(App::Parts{&settings, &keyring, &theme, &translator, &picker, nullptr, dir.filePath("autostart/e.desktop"), dir.filePath("cache")});
            QObject::connect(&app->engine, &QQmlEngine::warnings, &app->engine, [this](const QList<QQmlError> &errors) {
                for (const auto &error : errors) warnings << error.toString();
            });
            QVERIFY(app->load());
            app->panel.show();
            QVERIFY(QTest::qWaitForWindowExposed(window()));
            window()->requestActivate();
            QVERIFY(QTest::qWaitForWindowActive(window()));
        }
        ~World() { QCoreApplication::removeTranslator(&translator); }
    };
    std::unique_ptr<World> w;

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }
    void init() { w.reset(new World); }
    void cleanup() {
        const QStringList warnings = w->warnings;
        w.reset();
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }

    void insertOneImageLink() {
        w->start();
        w->press(Qt::Key_N, Qt::ControlModifier);
        QTRY_VERIFY(w->find("editor") && w->find("editor")->hasActiveFocus());
        QImage image(6, 6, QImage::Format_RGB32);
        image.fill(Qt::blue);
        QGuiApplication::clipboard()->setImage(image);
        w->press(Qt::Key_V, Qt::ControlModifier);
        w->app->store.save();
        const auto text = get(w->path("Untitled.md"));
        QCOMPARE(text.count("![]("), 1);
        QVERIFY(text.contains("![](.Untitled/IMG-"));
    }

    void writingANoteWithTheKeyboard() {
        w->start();
        w->press(Qt::Key_N, Qt::ControlModifier);
        QCOMPARE(w->app->store.page(), "note");
        QTRY_VERIFY(w->find("editor") && w->find("editor")->hasActiveFocus());
        w->type("- one");
        w->press(Qt::Key_Return);
        w->type("two");
        w->press(Qt::Key_Return);
        w->press(Qt::Key_Return);
        w->type("hey");
        w->press(Qt::Key_Left, Qt::ControlModifier | Qt::ShiftModifier);
        w->press(Qt::Key_B, Qt::ControlModifier);
        w->app->store.save();
        QCOMPARE(get(w->path("Untitled.md")), "# Untitled\n\n- one\n- two\n**hey**");
        w->press(Qt::Key_B, Qt::ControlModifier);
        w->press(Qt::Key_End);
        w->press(Qt::Key_Return);
        w->type("/h2");
        QTRY_VERIFY(w->named("slash")->property("opened").toBool());
        w->press(Qt::Key_Return);
        w->type("Next");
        w->app->store.save();
        QCOMPARE(get(w->path("Untitled.md")), "# Untitled\n\n- one\n- two\nhey\n## Next");
        QVERIFY(w->find("titleField"));
        w->find("titleField")->forceActiveFocus();
        w->press(Qt::Key_A, Qt::ControlModifier);
        w->type("Plans");
        w->press(Qt::Key_Return);
        QTRY_VERIFY(QFile::exists(w->path("Plans.md")));
        QVERIFY(get(w->path("Plans.md")).startsWith("# Plans\n\n- one"));
        w->press(Qt::Key_Escape);
        QCOMPARE(w->app->store.page(), "home");
    }

    void openingChangesNothingOnDisk() {
        const QString text = QString::fromUtf8("# Exact\r\n\r\nnon\u00a0breaking \u2028 line\r\n- [ ] task\r\n");
        w->start({"Exact.md", text, "b.md", "# B\n\nx"});
        const QByteArray before = get(w->path("Exact.md"));
        w->press(Qt::Key_Down);
        w->press(Qt::Key_Return);
        QTRY_VERIFY(w->find("editor"));
        w->press(Qt::Key_Right, Qt::AltModifier);
        w->press(Qt::Key_Escape);
        QCOMPARE(get(w->path("Exact.md")), before);
        for (const Note &note : w->app->store.notes())
            if (note.title == "Exact") w->app->store.openNote(note.id);
        QTRY_VERIFY(w->find("editor")->hasActiveFocus());
        w->press(Qt::Key_End, Qt::ControlModifier);
        w->type("z");
        w->app->store.save();
        QCOMPARE(get(w->path("Exact.md")), before + "z");
    }

    void searchingAndFinding() {
        w->start({"a.md", "# Alpha\n\nneedle one needle two", "b.md", "# Beta\n\nnothing"});
        w->press(Qt::Key_F, Qt::ControlModifier);
        w->type("needle");
        QTRY_COMPARE(w->app->store.results()->count(), 1);
        w->press(Qt::Key_Return);
        QCOMPARE(w->app->store.note()["title"].toString(), "Alpha");
        w->press(Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(w->find("findField") && w->find("findField")->hasActiveFocus());
        w->type("needle");
        QTRY_COMPARE(w->find("findCount")->property("text").toString(), "1 of 2");
        w->find("replaceField")->forceActiveFocus();
        w->type("pin");
        w->click("replaceAll");
        w->app->store.save();
        QCOMPARE(get(w->path("Alpha.md")), "# Alpha\n\npin one pin two");
    }

    void trashAskingAndRestoring() {
        w->start({"Work/a.md", "# A\n\nx"});
        w->press(Qt::Key_Down);
        w->press(Qt::Key_Delete);
        QObject *ask = w->named("ask");
        QTRY_VERIFY(ask->property("opened").toBool());
        w->press(Qt::Key_Escape);
        QTRY_VERIFY(!ask->property("visible").toBool());
        QVERIFY(QFile::exists(w->path("Work/a.md")));
        w->app->store.trashItems({"folder:Work"});
        w->click("trashButton");
        QCOMPARE(w->app->store.page(), "trash");
        w->app->store.restore(w->app->store.trash()->keys().first());
        QVERIFY(QFile::exists(w->path("Work/a.md")));
    }

    void openingNeverMarksANoteAsEdited() {
        w->start({"n.md", "# Other title\n\ntext\n| a | b |\n|---|---|\n| 1 | 2 |\n"});
        const QDateTime modified = w->app->store.notes().first().modifiedAt;
        w->app->store.openNote(w->app->store.notes().first().id);
        QTRY_VERIFY(w->find("editor") && w->find("editor")->hasActiveFocus());
        w->press(Qt::Key_Down);
        QTest::qWait(1300);
        QCOMPARE(w->app->store.notes().first().modifiedAt, modified);
        QVERIFY(QFile::exists(w->path("n.md")));
    }

    void renderedBlocksTakeTheirRoom() {
        QImage picture(300, 200, QImage::Format_RGB32);
        picture.fill(Qt::red);
        QTemporaryDir temp;
        QVERIFY(picture.save(temp.filePath("p.png")));
        QDir().mkpath(w->path(".n"));
        QVERIFY(QFile::copy(temp.filePath("p.png"), w->path(".n/p.png")));
        w->start({"n.md", "# N\n\ntext\n![x](.n/p.png)\nafter\n```mermaid\ngraph TD\nA-->B\n```\n$$\nx^2\n$$\n| a | b |\n|---|---|\n| 1 | 2 |\n- [ ] do\nend"});
        w->app->store.openNote(w->app->store.notes().first().id);
        QTRY_VERIFY(w->find("editor"));
        auto *editor = w->find("editor");
        const QString body = editor->property("text").toString();
        auto y = [&](const QString &text) {
            QRectF rect;
            QMetaObject::invokeMethod(editor, "positionToRectangle", Q_RETURN_ARG(QRectF, rect), Q_ARG(int, int(body.indexOf(text))));
            return rect.y();
        };
        QTRY_VERIFY(y("after") - y("text") > 200 && y("after") - y("text") < 330);
        QTRY_VERIFY_WITH_TIMEOUT(y("$$") - y("after") > 110, 20000);
        QTRY_VERIFY_WITH_TIMEOUT(y("| a") - y("$$") > 20, 20000);
        QCOMPARE(editor->property("text").toString(), body);
    }

    void inlineFormulasAreDrawnInTheLine() {
        w->start({"m.md", "# M\n\nstart\nThe area is $\\pi r^2$ and $\\frac{a}{b}$ here.\nend"});
        w->app->store.openNote(w->app->store.notes().first().id);
        QTRY_VERIFY(w->find("editor"));
        auto *editor = w->find("editor");
        const QString body = editor->property("text").toString();
        auto rect = [&](qsizetype position) {
            QRectF found;
            QMetaObject::invokeMethod(editor, "positionToRectangle", Q_RETURN_ARG(QRectF, found), Q_ARG(int, int(position)));
            return found;
        };
        const double before = rect(body.indexOf(" and")).x() - rect(body.indexOf("$")).x();
        QVERIFY(QTest::qWaitFor([&] { return rect(body.indexOf(" and")).x() - rect(body.indexOf("$")).x() < before / 1.5; }, 20000));
        QVERIFY(rect(body.indexOf(" and")).x() - rect(body.indexOf("$")).x() > 15);
        if (qEnvironmentVariableIsSet("EDGEMARK_SHOTS")) QTest::qWait(500), w->window()->grabWindow().save(qEnvironmentVariable("EDGEMARK_SHOTS") + "/inline.png");
        QCOMPARE(editor->property("text").toString(), body);
    }

    void aSuggestedReminderIsMarked() {
        w->start({"r.md", "# R\n\nx"});
        const QString id = w->app->store.notes().first().id;
        w->app->store.openNote(id);
        QObject *menu = w->named("menu");
        QVariant entries;
        QMetaObject::invokeMethod(w->window(), "reminderEntries", Q_RETURN_ARG(QVariant, entries), Q_ARG(QVariant, id));
        QMetaObject::invokeMethod(menu, "offer", Q_ARG(QVariant, entries), Q_ARG(QVariant, QVariant::fromValue<QObject *>(w->find("editor"))), Q_ARG(QVariant, 0), Q_ARG(QVariant, 0));
        menu->setProperty("about", id);
        QTRY_VERIFY(menu->property("opened").toBool());
        emit w->app->store.reminderSuggested(id, "in3h");
        QQuickItem *entry = nullptr;
        QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem *, entry), Q_ARG(int, 1));
        QVERIFY(entry);
        QCOMPARE(entry->property("entry").toMap()["badge"].toString(), "Suggested");
        w->press(Qt::Key_Escape);
        QTRY_VERIFY(!menu->property("visible").toBool());
    }

    void obviousTyposAreFixedAndUndoIsRemembered() {
        const QString language = QLocale::system().name(), dictionaries = w->dir.filePath("words");
        QVERIFY(put(dictionaries + "/" + language + ".aff", "SET UTF-8\nTRY abcdefghijklmnopqrstuvwxyz\n"));
        QVERIFY(put(dictionaries + "/" + language + ".dic", "2\nthe\ncat\n"));
        const auto back = qScopeGuard([] { qunsetenv("DICPATH"); });
        qputenv("DICPATH", dictionaries.toUtf8());
        w->start({"t.md", "# T\n\n"});
        w->settings.set("autocorrect", true);
        w->app->store.openNote(w->app->store.notes().first().id);
        QTRY_VERIFY(w->find("editor") && w->find("editor")->hasActiveFocus());
        w->type("teh cat");
        QTRY_COMPARE(w->find("editor")->property("text").toString(), "the cat");
        w->press(Qt::Key_A, Qt::ControlModifier);
        w->press(Qt::Key_Delete);
        w->type("teh");
        w->type(" ");
        w->press(Qt::Key_Z, Qt::ControlModifier);
        w->press(Qt::Key_A, Qt::ControlModifier);
        w->press(Qt::Key_Delete);
        w->type("teh cat");
        QCOMPARE(w->find("editor")->property("text").toString(), "teh cat");
    }

    void gistsUpdateFromTheirFolder() {
        const QString remote = w->dir.filePath("remote.git"), gist = w->dir.filePath("gist.git"), seed = w->dir.filePath("seed");
        for (const QString &bare : {remote, gist}) Shell::run("git", {"init", "-q", "--bare", "-b", "main", bare});
        QVERIFY(put(seed + "/run.py", "print(1)\n"));
        for (const QStringList &step : {QStringList{"init", "-q"}, {"add", "-A"}, {"-c", "user.name=T", "-c", "user.email=t@example.invalid", "-c", "commit.gpgsign=false", "commit", "-qm", "x"}, {"push", "-q", gist, "HEAD:main"}}) GitRepo(seed).git(step);
        QVERIFY(put(w->path("a.md"), "# A\n"));
        QDir().mkpath(w->path("Gists"));
        GitRepo(w->path(".")).git({"init", "-q"});
        GitRepo(w->path(".")).git({"remote", "add", "origin", remote});
        w->settings.set("syncAccount", "tester");
        w->settings.set("guardEnabled", false);
        w->start();
        auto *sync = w->app->store.gitSync();
        sync->gists.list = [](const QString &) { return Gists::Outcome<QList<Gists::Gist>>{QList<Gists::Gist>{{"abc123", "Tools", {"run.py"}, true}}, {}}; };
        sync->gists.cloneUrl = [gist](const QString &, const QString &) { return gist; };
        w->settings.set("syncEnabled", true);
        QTRY_VERIFY(w->app->store.sync()["active"].toBool());
        w->app->store.openFolder("Gists");
        QTRY_VERIFY(w->find("updateGists"));
        QTRY_VERIFY(!w->app->store.busy());
        QTest::qWait(300);
        w->click("updateGists");
        QTRY_VERIFY(w->find("toast"));
        QCOMPARE(w->find("toast")->property("text").toString(), "1 new gist from GitHub");
        QTRY_COMPARE(w->app->store.rows()->count(), 1);
        QCOMPARE(w->app->store.rows()->rows().first()["title"].toString(), "run.py");
        GitRepo(w->path("Gists/Tools")).git({"remote", "set-url", "origin", "https://tester@gist.github.com/abc123.git"});
        QMetaObject::invokeMethod(w->find("home"), "rowMenu", Q_ARG(QVariant, w->app->store.rows()->rows().first()), Q_ARG(QVariant, QVariant::fromValue(w->find("noteList"))), Q_ARG(QVariant, 10), Q_ARG(QVariant, 10));
        QTRY_VERIFY(w->named("menu")->property("opened").toBool());
        QStringList entries;
        for (int i = 0; i < w->named("menu")->property("count").toInt(); ++i) {
            QQuickItem *entry = nullptr;
            QMetaObject::invokeMethod(w->named("menu"), "itemAt", Q_RETURN_ARG(QQuickItem *, entry), Q_ARG(int, i));
            if (entry) entries << entry->property("text").toString();
        }
        QVERIFY2(entries.contains("Copy Gist Link") && entries.contains("Open Gist on GitHub"), qPrintable(entries.join('|')));
        w->press(Qt::Key_Escape);
        QSignalSpy asked(&w->app->store, &Store::gistTrashAsked);
        w->app->store.trashItems({w->app->store.rows()->rows().first()["key"].toString()});
        QCOMPARE(asked.takeFirst().first().toStringList(), QStringList{"Tools (Public gist)"});
        w->press(Qt::Key_Escape);
        QTest::qWait(200);
    }

    void versionsAndRestore() {
        w->start({"v.md", "# V\n\nold"});
        const GitRepo repo(w->path("."));
        repo.git({"init", "-q"});
        const QStringList me{"-c", "user.name=T", "-c", "user.email=t@example.invalid", "-c", "commit.gpgsign=false"};
        repo.git({"add", "-A"});
        repo.git(me + QStringList{"commit", "-qm", "one"});
        QVERIFY(put(w->path("v.md"), "# V\n\nnew"));
        repo.git({"add", "-A"});
        repo.git(me + QStringList{"commit", "-qm", "two"});
        w->app->store.reload();
        w->app->store.openNote(w->app->store.notes().first().id);
        QTRY_VERIFY(w->find("historyButton"));
        QTRY_VERIFY(w->find("historyButton")->mapToScene({}).x() > 200);
        w->click("historyButton");
        QTRY_COMPARE(w->app->store.versions()->count(), 2);
        if (qEnvironmentVariableIsSet("EDGEMARK_SHOTS")) QTest::qWait(500), w->window()->grabWindow().save(qEnvironmentVariable("EDGEMARK_SHOTS") + "/history.png");
        w->app->store.restoreVersion(1);
        QTRY_COMPARE(get(w->path("V.md")), "# V\n\nold");
        QTRY_VERIFY(!w->app->store.busy());
    }

    void exportingMarkdownCarriesItsImages() {
        w->start({".Trip/p 1.png", "png", "Trip.md", "# Trip\n\n![a](.Trip/p%201.png) ![b](https://x.y/z.png) ![c](../../secret.png)"});
        w->picker.answer = QUrl::fromLocalFile(w->dir.filePath("out/Trip.md"));
        QDir().mkpath(w->dir.filePath("out"));
        w->app->desk.exportMarkdown(w->app->store.notes().first().id);
        QCOMPARE(w->picker.suggested, "Trip.md");
        QCOMPARE(get(w->dir.filePath("out/Trip.md")), "# Trip\n\n![a](Trip-images/p%201.png) ![b](https://x.y/z.png) ![c](../../secret.png)");
        QCOMPARE(get(w->dir.filePath("out/Trip-images/p 1.png")), "png");
    }

    void settingUpEncryptionFromANote() {
        w->start({"s.md", "# S\n\nsecret"});
        const QString id = w->app->store.notes().first().id;
        QMetaObject::invokeMethod(w->window(), "encrypt", Q_ARG(QVariant, id));
        QTRY_VERIFY(w->find("setUpKey"));
        w->click("setUpKey");
        if (qEnvironmentVariableIsSet("EDGEMARK_SHOTS")) QTest::qWait(200), w->click("usePass"), QTest::qWait(200), w->window()->grabWindow().save(qEnvironmentVariable("EDGEMARK_SHOTS") + "/pass.png");
        w->click("haveKey");
        QTRY_VERIFY(w->find("pasteKey"));
        const QString key = w->app->store.generateKey();
        w->app->store.useKey(key);
        QTRY_VERIFY(w->app->store.unlocked());
        QTRY_VERIFY(w->named("ask")->property("opened").toBool());
        w->press(Qt::Key_Escape);
        w->app->store.encrypt(id);
        QVERIFY(get(w->path("s.md.age")).startsWith("-----BEGIN AGE"));
    }

    void everySettingsTabAndTheHelpOpen() {
        w->start({"a.md", "# A\n"});
        QVERIFY(w->app->look.property("onAccent").value<QColor>().lightnessF() < 0.2);
        w->click("settingsButton");
        for (const char *tab : {"behavior", "editor", "keyboard", "tags", "sync", "security", "about", "general"}) {
            w->click(QString("tab-") + tab);
            QTest::qWait(20);
            if (qEnvironmentVariableIsSet("EDGEMARK_SHOTS")) QTest::qWait(300), w->window()->grabWindow().save(qEnvironmentVariable("EDGEMARK_SHOTS") + "/tab-" + tab + ".png");
        }
        w->click("autostart");
        QVERIFY(w->app->desk.autostart());
        w->press(Qt::Key_F1);
        QTRY_VERIFY(w->named("help")->property("opened").toBool());
        w->press(Qt::Key_Escape);
        QTRY_VERIFY(!w->named("help")->property("visible").toBool());
        w->press(Qt::Key_Escape);
        QVERIFY(w->find("noteList"));
        w->app->desk.setAutostart(true);
        QVERIFY(get(w->dir.filePath("autostart/e.desktop")).contains("Exec=edgemark start"));
        w->app->desk.setAutostart(false);
        QVERIFY(!w->app->desk.autostart());
    }

    void thePanelHidesWhenLeft() {
        w->start();
        auto &panel = w->app->panel;
        w->settings.set("hideDelay", 0.0);
        panel.pointerInside(true);
        panel.setPinned(true);
        panel.pointerInside(false);
        QTest::qWait(30);
        QVERIFY(panel.isOpen());
        panel.setPinned(false);
        QTRY_VERIFY(!panel.isOpen());
        w->app->obey("toggle");
        QVERIFY(panel.isOpen());
        w->settings.set("dismissal", "toggle");
        panel.pointerInside(true);
        panel.pointerInside(false);
        QTest::qWait(30);
        QVERIFY(panel.isOpen());
        panel.edgeTouched("left", nullptr);
        QVERIFY(panel.isOpen());
        panel.edgeTouched(panel.side(), nullptr);
        QVERIFY(!panel.isOpen());
        const QList<QRect> screens{{0, 0, 100, 100}, {100, 0, 100, 100}};
        QVERIFY(Panel::sharedEdge(screens[0], screens, "right"));
        QVERIFY(!Panel::sharedEdge(screens[0], screens, "left"));
    }

    void doubleClickingAFolderOpensOnlyThatFolder_data() {
        QTest::addColumn<bool>("singleClick");
        QTest::newRow("single click opens") << true;
        QTest::newRow("double click opens") << false;
    }

    void doubleClickingAFolderOpensOnlyThatFolder() {
        QFETCH(bool, singleClick);
        w->settings.set("singleClick", singleClick);
        w->start({"Alpha/one.md", "# one\n", "Alpha/Inner/deep.md", "# deep\n"});
        auto *list = w->find("noteList");
        QVERIFY(list);
        QTRY_COMPARE(list->property("count").toInt(), 1);
        const QPoint at = list->mapToScene(QPointF(80, 29)).toPoint();
        int time = 100000;
        for (const bool down : {true, false, true, false}) {
            qt_handleMouseEvent(w->window(), at, w->window()->mapToGlobal(at), down ? Qt::LeftButton : Qt::NoButton, Qt::LeftButton,
                                down ? QEvent::MouseButtonPress : QEvent::MouseButtonRelease, {}, time);
            QTest::qWait(100);
            time += 100;
        }
        QCOMPARE(w->app->store.property("folder").toString(), "Alpha");
    }
};

QTEST_MAIN(WindowTests)
#include "window_tests.moc"
