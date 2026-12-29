// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#include "cli.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QSaveFile>
#include <cstdio>
#include <unistd.h>

#include "filerules.h"
#include "gitsync.h"
#include "keyring.h"
#include "notetext.h"
#include "secretguard.h"
#include "sidecar.h"
#include "tasks.h"
#include "vault.h"

namespace {

const char *usage = R"(EdgeMark, Markdown notes at the edge of the screen

  edgemark                     Open the panel
  edgemark toggle              Open or close the panel
  edgemark hide                Close the panel
  edgemark start               Run in the background, ready at the edge

  edgemark list [FOLDER]       List notes
  edgemark show NOTE           Print a note
  edgemark search TEXT         Find notes by title or content
  edgemark todos               List open tasks
  edgemark new TITLE [FOLDER]  Make a note, with its text from standard input
  edgemark append NOTE         Add standard input to the end of a note
  edgemark trash NOTE          Move a note to the trash
  edgemark history NOTE        List the versions of a note
  edgemark history NOTE COMMIT Print one version
  edgemark sync                Commit, pull and push now
  edgemark skill install       Install the skill that teaches agents these commands

NOTE is a title or a path in the notes folder.

  --json                       Print JSON
  --folder PATH                Use another notes folder
  --help, --version
)";

int fail(const QString &message) {
    fprintf(stderr, "edgemark: %s\n", qPrintable(message));
    return 1;
}

void print(const QString &text) {
    const QByteArray data = text.toUtf8();
    fwrite(data.constData(), 1, size_t(data.size()), stdout);
    if (!data.endsWith('\n')) fputc('\n', stdout);
}

void print(const QJsonArray &array) {
    print(QString::fromUtf8(QJsonDocument(array).toJson()));
}

QString input() {
    if (isatty(STDIN_FILENO)) return {};
    QFile file;
    return file.open(STDIN_FILENO, QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}

QJsonObject describe(const Note &note) {
    return {{"title", note.title}, {"path", note.diskPath()}, {"folder", note.folder}, {"modified", note.modifiedAt.toUTC().toString(Qt::ISODate)},
            {"tags", QJsonArray::fromStringList(note.tags)}, {"encrypted", note.encrypted}};
}

int mergeIndex(const QString &base, const QString &ours, const QString &theirs) {
    auto read = [](const QString &path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()) : QJsonDocument();
    };
    const QJsonDocument here = read(ours), there = read(theirs);
    if (!here.isObject() || !there.isObject()) return fail("the notes' metadata can't be read");
    QSaveFile file(ours);
    const QByteArray joined = Sidecar::encode(Sidecar::merged(read(base).object(), here.object(), there.object()));
    if (!file.open(QIODevice::WriteOnly) || file.write(joined) != joined.size() || !file.commit()) return fail(file.errorString());
    return 0;
}

} // namespace

bool Cli::needsWindow(const QStringList &arguments) {
    static const QStringList window{"open", "toggle", "hide", "start"};
    return arguments.isEmpty() || (arguments.size() == 1 && window.contains(arguments.first()));
}

QString Cli::serverName() {
    return QString("edgemark-%1").arg(getuid());
}

bool Cli::tell(const QString &message) {
    QLocalSocket socket;
    socket.connectToServer(serverName());
    if (!socket.waitForConnected(500)) return false;
    socket.write(message.toUtf8() + '\n');
    return socket.waitForBytesWritten(1000);
}

int Cli::run(const QStringList &given, Settings &settings) {
    QStringList arguments = given;
    const bool json = arguments.removeAll("--json") > 0;
    QString root = settings.value("notesFolder").toString();
    if (const qsizetype at = arguments.indexOf("--folder"); at >= 0) {
        if (at + 1 >= arguments.size()) return fail("--folder needs a path");
        root = QDir(arguments.takeAt(at + 1)).absolutePath();
        arguments.removeAt(at);
    }
    const QString command = arguments.value(0), second = arguments.value(2), first = command == "list" ? QDir::cleanPath(arguments.value(1)) : arguments.value(1);
    if (command == "--help" || command == "-h" || command == "help") return print(QString(usage)), 0;
    if (command == "--version") return print("edgemark " + QCoreApplication::applicationVersion()), 0;
    if (command == "merge-index" && arguments.size() == 4) return mergeIndex(first, second, arguments.value(3));
    if (command == "skill") {
        if (first != "install") return fail("use: edgemark skill install");
        const QString path = QDir::homePath() + "/.agents/skills/edgemark/SKILL.md";
        QFile skill(":/SKILL.md");
        QDir().mkpath(QFileInfo(path).path());
        QSaveFile file(path);
        if (!skill.open(QIODevice::ReadOnly) || !file.open(QIODevice::WriteOnly) || file.write(skill.readAll()) < 0 || !file.commit()) return fail(file.errorString());
        return print("Installed " + path), 0;
    }
    static const QHash<QString, int> needed{{"list", 0}, {"todos", 0}, {"sync", 0}, {"show", 1}, {"search", 1}, {"new", 1}, {"append", 1}, {"trash", 1}, {"history", 1}};
    if (!needed.contains(command)) return fail("unknown command " + command + ", see edgemark --help");
    if (arguments.size() <= needed.value(command)) return fail(command + " needs an argument, see edgemark --help");
    if (!QDir(root).exists() && command != "new") return fail("there is no notes folder at " + root);

    Vault vault(root);
    if (!vault.open()) return fail(vault.error());
    const QList<Note> notes = vault.loadNotes();
    auto finished = [&] {
        tell("reload");
        return 0;
    };
    auto find = [&](const QString &name, QString *why) -> const Note * {
        QList<const Note *> found;
        for (const Note &note : notes) {
            if (note.diskPath() == name) return &note;
            if (note.title.compare(name, Qt::CaseInsensitive) == 0) found << &note;
        }
        if (found.size() == 1) return found.first();
        QStringList paths;
        for (const Note *note : found) paths << note->diskPath();
        *why = found.isEmpty() ? "there is no note called " + name : "more than one note is called " + name + ", use a path: " + paths.join(", ");
        return nullptr;
    };
    auto listing = [&](const QList<const Note *> &all) {
        QJsonArray array;
        QString text;
        for (const Note *note : all) {
            array << describe(*note);
            text += note->diskPath() + "\n";
        }
        if (json) print(array);
        else if (!text.isEmpty()) print(text);
        return 0;
    };

    if (command == "list" || command == "search") {
        QList<const Note *> found;
        for (const Note &note : notes) {
            const bool listed = command == "list" ? first.isEmpty() || note.folder == first || note.folder.startsWith(first + "/")
                                                  : note.title.contains(first, Qt::CaseInsensitive) || note.content.contains(first, Qt::CaseInsensitive);
            if (listed) found << &note;
        }
        std::stable_sort(found.begin(), found.end(), [](const Note *a, const Note *b) { return a->modifiedAt > b->modifiedAt; });
        return listing(found);
    }
    if (command == "todos") {
        QList<Todo> open;
        for (const Note &note : notes) {
            if (note.encrypted || note.isGist()) continue;
            for (const Todo &todo : Tasks::scan(note.content, note.diskPath()))
                if (!todo.done) open << todo;
        }
        QJsonArray array;
        QString text;
        for (const Todo &todo : Tasks::sorted(open, QDate::currentDate().toString("yyyy-MM-dd"))) {
            array << QJsonObject{{"text", todo.text}, {"due", todo.due}, {"time", todo.time}, {"path", todo.path}, {"line", todo.line + 1}};
            text += QString("%1:%2: %3%4\n").arg(todo.path).arg(todo.line + 1).arg(todo.text, todo.due.isEmpty() ? QString() : " (" + todo.when() + ")");
        }
        if (json) print(array);
        else if (!text.isEmpty()) print(text);
        return 0;
    }
    if (command == "new") {
        Note note;
        note.id = Vault::newId();
        note.folder = QDir::cleanPath(second);
        if (QDir::isAbsolutePath(second) || (note.folder + "/").startsWith("../")) return fail("the folder must be inside the notes folder");
        note.title = first;
        for (const Note &other : notes)
            if (other.folder == note.folder && other.title.compare(first, Qt::CaseInsensitive) == 0) return fail(other.diskPath() + " already exists");
        if (Vault::isGistFolder(note.folder)) return fail("publish gists from the panel");
        note.createdAt = note.modifiedAt = QDateTime::currentDateTimeUtc();
        note.content = "# " + first + "\n\n" + input();
        if (!vault.write(note)) return fail(vault.error());
        print(json ? QString::fromUtf8(QJsonDocument(describe(note)).toJson()) : note.diskPath());
        return finished();
    }
    if (command == "sync") {
        const SyncOptions options = settings.syncOptions();
        if (!options.enabled) return fail("sync is off, connect a repository in Settings > Sync");
        Keyring keyring;
        GitSync sync;
        sync.scorer = SecretGuard::jev([&] {
            const auto stored = keyring.read("typesafe");
            return stored ? *stored : qEnvironmentVariable("TYPESAFE_API_KEY");
        });
        QObject::connect(&sync, &GitSync::optionsChanged, &settings, &Settings::storeSyncOptions);
        sync.configure(root, options);
        if (!sync.active()) return fail("the notes folder isn't connected to a repository");
        sync.syncNow();
        tell("reload");
        const SyncState state = sync.state();
        if (state.kind == SyncState::Error) return fail(state.message);
        if (state.kind == SyncState::Conflict) return fail("both sides changed " + state.files.join(", "));
        if (state.kind == SyncState::Held) return fail("held back, may contain secrets: " + state.files.join(", "));
        return print("Synced"), 0;
    }

    QString why;
    const Note *found = find(first, &why);
    if (!found) return fail(why);
    Note note = *found;
    if (command == "history") {
        const QString gist = GistTrash::gistFolder(note.folder), folder = gist.isEmpty() ? root : root + "/" + gist;
        const GitRepo repo(folder);
        if (!repo.isRepo()) return fail("this note has no history yet, its folder isn't a git repository");
        const auto versions = repo.history(GitRepo::resolve(root + "/" + note.diskPath()).mid(repo.path().size() + 1));
        QJsonArray array;
        QString text;
        for (const auto &version : versions) {
            if (!second.isEmpty() && version.commit.startsWith(second)) {
                const auto data = repo.contentAt(version);
                if (!data) return fail("that version couldn't be read");
                fwrite(data->constData(), 1, size_t(data->size()), stdout);
                return 0;
            }
            array << QJsonObject{{"commit", version.commit}, {"date", version.date.toUTC().toString(Qt::ISODate)}, {"message", version.subject}, {"path", version.path}};
            text += version.commit.left(10) + "  " + version.date.toString("yyyy-MM-dd HH:mm") + "  " + version.subject + "\n";
        }
        if (!second.isEmpty()) return fail("there is no version " + second);
        if (json) print(array);
        else if (!text.isEmpty()) print(text);
        return 0;
    }
    if (command == "trash") {
        if (note.isGist()) return fail("remove gists from the panel, which asks what to do on GitHub");
        if (!vault.trash(note)) return fail(vault.error());
        return finished();
    }
    if (note.locked) return fail(note.diskPath() + " is encrypted, open it in the panel");
    if (command == "show") {
        if (!json) return print(note.content), 0;
        QJsonObject object = describe(note);
        object["content"] = note.content;
        return print(QString::fromUtf8(QJsonDocument(object).toJson())), 0;
    }
    const QString added = input();
    if (added.isEmpty()) return fail("nothing came in on standard input");
    note.content += (note.content.endsWith('\n') || note.content.isEmpty() ? "" : "\n") + added;
    note.modifiedAt = QDateTime::currentDateTimeUtc();
    if (!vault.write(note)) return fail(vault.error());
    return finished();
}
