#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

#include "idebridge.h"
#include "settings.h"
#include "tasks.h"

namespace {

QByteArray masked(const QByteArray &payload, quint8 opcode = 1) {
    QByteArray frame(1, char(0x80 | opcode));
    if (payload.size() < 126) frame += char(0x80 | payload.size());
    else frame += QByteArray(1, char(0x80 | 126)) + char(payload.size() >> 8) + char(payload.size() & 0xFF);
    const QByteArray mask = "abcd";
    frame += mask;
    for (qsizetype i = 0; i < payload.size(); ++i) frame += char(payload[i] ^ mask[i % 4]);
    return frame;
}

QByteArray hello(const QString &token) {
    return "GET / HTTP/1.1\r\nHost: x\r\nUpgrade: websocket\r\nSec-WebSocket-Protocol: mcp\r\n"
           "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nX-Claude-Code-Ide-Authorization: " + token.toLatin1() + "\r\n\r\n";
}

} // namespace

class ToolsTests : public QObject {
    Q_OBJECT

private slots:
    void todosAreFoundAndSorted() {
        const QString text = "- [ ] later due:2026-11-05\n```\n- [ ] code\n```\n  * [x] done\n- [ ] ring due:2026-11-02T15:30 now\n"
                             "- [ ] someday\n- [ ] late due:2026-10-01\n- [] no\n-[ ] no\n- [ ] bad due:2026-1-1";
        const auto todos = Tasks::scan(text, "a.md");
        QCOMPARE(todos.size(), 6);
        QVERIFY(todos[1].done);
        QCOMPARE(todos[2].text, "ring now");
        QCOMPARE(todos[2].when(), "2026-11-02 15:30");
        QStringList order;
        for (const Todo &todo : Tasks::sorted(todos, "2026-11-02")) order << todo.text;
        QCOMPARE(order, (QStringList{"late", "ring now", "later", "done", "someday", "bad due:2026-1-1"}));
    }

    void tickingATodoChangesOnlyItsLine() {
        const QString text = "# T\r\n- [ ] a [ ] b\r\n- [X] c";
        const auto todos = Tasks::scan(text, "a.md");
        QCOMPARE(*Tasks::toggled(todos[0], text), "# T\r\n- [x] a [ ] b\r\n- [X] c");
        QCOMPARE(*Tasks::toggled(todos[1], text), "# T\r\n- [ ] a [ ] b\r\n- [ ] c");
        QVERIFY(!Tasks::toggled(todos[0], "changed\n" + text));
    }

    void trashingTheLastGistFileAsksAboutTheGist() {
        const QSet<QString> gists{"Gists/a", "Gists/b"};
        auto files = [](const QString &folder) { return folder == "Gists/a" ? QStringList{"x.md"} : QStringList{"y.md", "z.bin"}; };
        const QList<GistTrash::Item> notes{{"1", "Gists/a", "x.md"}, {"2", "Gists/b", "y.md"}, {"3", "Work", "w.md"}};
        auto plan = GistTrash::plan(notes, {"Old"}, gists, files);
        QCOMPARE(plan.gists, QStringList{"Gists/a"});
        QCOMPARE(plan.notes, (QStringList{"2", "3"}));
        QCOMPARE(plan.folders, QStringList{"Old"});
        plan = GistTrash::plan({}, {"Gists"}, gists, files);
        QCOMPARE(plan.gists, (QStringList{"Gists/a", "Gists/b"}));
        QVERIFY(plan.folders.isEmpty());
    }

    void reminderTimes() {
        const QDateTime friday(QDate(2026, 10, 30), QTime(18, 30));
        QCOMPARE(Reminders::trigger("tonight", friday).at, QDateTime(QDate(2026, 10, 30), QTime(20, 0)));
        QCOMPARE(Reminders::trigger("tomorrowMorning", friday).at, QDateTime(QDate(2026, 10, 31), QTime(9, 0)));
        QCOMPARE(Reminders::trigger("everyWeekday", friday).at, QDateTime(QDate(2026, 11, 2), QTime(9, 0)));
        QVERIFY(Reminders::available(friday).contains("tonight"));
        QVERIFY(!Reminders::available(friday.addSecs(3600)).contains("tonight"));
    }

    void settingsPersistAndStayInRange() {
        QTemporaryDir dir;
        const QString file = dir.filePath("s.ini");
        {
            Settings settings(file);
            QCOMPARE(settings.value("panelWidth").toInt(), 480);
            QVERIFY(!settings.syncOptions().enabled);
            settings.set("panelWidth", 99999);
            settings.set("fontSize", "junk");
            settings.set("tagLabels", QVariantMap{{"red", "Urgent"}});
            SyncOptions options = settings.syncOptions();
            options.hiddenGists << "abc";
            settings.storeSyncOptions(options);
        }
        Settings settings(file);
        QCOMPARE(settings.value("panelWidth").toInt(), 2400);
        QCOMPARE(settings.value("fontSize").toInt(), 16);
        QCOMPARE(settings.value("tagLabels").toMap().value("red").toString(), "Urgent");
        QVERIFY(settings.syncOptions().hiddenGists.contains("abc"));
    }

    void aFreshInstallKnowsNobody() {
        QTemporaryDir dir;
        const Settings settings(dir.filePath("s.ini"));
        for (const char *key : {"syncAccount", "recipient"}) QCOMPARE(settings.value(key).toString(), "");
        for (const char *key : {"locations", "hiddenGists", "allowedHashes"}) QVERIFY(settings.value(key).toStringList().isEmpty());
        QVERIFY(!settings.value("syncEnabled").toBool());
        QCOMPARE(settings.value("notesFolder").toString(), QDir::homePath() + "/EdgeMark");
    }

    void claudeSeesTheSelection() {
        QTemporaryDir dir;
        IdeBridge bridge(dir.path());
        bridge.start(dir.path());
        const QString lock = QString("%1/ide/%2.lock").arg(dir.path()).arg(bridge.port());
        QFile file(lock);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(QJsonDocument::fromJson(file.readAll()).object()["authToken"].toString(), bridge.token());
        QCOMPARE(QFileInfo(lock).permissions() & (QFile::ReadGroup | QFile::ReadOther), QFile::Permissions());

        bridge.selection("# T\nabc\ndef", 4, 7, "/n/a b.md");
        bridge.mention("# T\nabc\ndef", 4, 8, "/n/a b.md");
        QTcpSocket socket;
        socket.connectToHost(QHostAddress::LocalHost, bridge.port());
        QByteArray received;
        connect(&socket, &QTcpSocket::readyRead, &socket, [&] { received += socket.readAll(); });
        QTRY_COMPARE(socket.state(), QAbstractSocket::ConnectedState);
        socket.write(hello(bridge.token()));
        QTRY_VERIFY(received.contains("at_mentioned"));
        QVERIFY(received.contains("s3pPLMBiTxaQ9kYGzzhZRbK+xOo="));
        QVERIFY(received.contains("\"text\":\"abc\""));
        QVERIFY(received.contains("a%20b.md"));
        QVERIFY(received.contains("\"lineEnd\":1,\"lineStart\":1"));
        const QByteArray ask = masked(R"({"jsonrpc":"2.0","id":7,"method":"initialize"})");
        socket.write(ask.left(9));
        socket.flush();
        QTest::qWait(20);
        socket.write(ask.mid(9));
        QTRY_VERIFY(received.contains("\"id\":7"));
        socket.write(masked("p", 9));
        QTRY_VERIFY(received.contains(QByteArray("\x8A\x01p")));
        bridge.stop();
        QVERIFY(!QFile::exists(lock));
    }

    void strangersAreRefused() {
        QTemporaryDir dir;
        IdeBridge bridge(dir.path());
        bridge.start(dir.path());
        bridge.selection("secret", 0, 6, "/n/a.md");
        QTcpSocket socket;
        QByteArray received;
        connect(&socket, &QTcpSocket::readyRead, &socket, [&] { received += socket.readAll(); });
        socket.connectToHost(QHostAddress::LocalHost, bridge.port());
        QTRY_COMPARE(socket.state(), QAbstractSocket::ConnectedState);
        socket.write(hello("wrong"));
        QTRY_COMPARE(socket.state(), QAbstractSocket::UnconnectedState);
        QVERIFY(received.startsWith("HTTP/1.1 401") && !received.contains("secret"));
    }

    void reminderSuggestionsNeedAConfidentAnswer() {
        const QDateTime evening(QDate(2026, 12, 25), QTime(19, 30));
        const QJsonObject body = QJsonDocument::fromJson(Reminders::suggestionBody("T", QString(5000, 'x'), evening)).object();
        QCOMPARE(body["state"]["now"].toString(), "Friday 19:30");
        QCOMPARE(body["state"]["note"]["text"].toString().size(), 4000);
        const QStringList choices = body["questions"]["reminder"]["criteria"].toObject().keys();
        QVERIFY(choices.contains("none") && choices.contains("in1h") && !choices.contains("tonight"));
        const QByteArray sure = R"({"answers":{"reminder":{"choice":"in1h","probabilities":{"in1h":0.7}}}})";
        QCOMPARE(Reminders::parseSuggestion(sure, {"in1h"}), "in1h");
        QCOMPARE(Reminders::parseSuggestion(sure, {"in3h"}), "");
        QCOMPARE(Reminders::parseSuggestion(QByteArray(sure).replace("0.7", "0.4"), {"in1h"}), "");
        QCOMPARE(Reminders::parseSuggestion("nonsense", {"in1h"}), "");
    }
};

QTEST_GUILESS_MAIN(ToolsTests)
#include "tools_tests.moc"
