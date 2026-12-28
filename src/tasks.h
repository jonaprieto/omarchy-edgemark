// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#pragma once

#include <QDateTime>
#include <QList>
#include <QSet>
#include <QStringList>
#include <functional>
#include <optional>

struct Todo {
    QString path;
    int line = 0;
    QString raw, text, due, time;
    bool done = false;

    QString when() const { return time.isEmpty() ? due : due + " " + time; }
};

namespace Tasks {
enum Group { Overdue, Today, Dated, Undated };

QList<Todo> scan(const QString &text, const QString &path);
Group group(const Todo &todo, const QString &today);
QList<Todo> sorted(QList<Todo> todos, const QString &today);
std::optional<QString> toggled(const Todo &todo, const QString &text);
} // namespace Tasks

namespace GistTrash {
struct Item {
    QString id, folder, file;
};
struct Plan {
    QStringList gists, notes, folders;
};
QString gistFolder(const QString &folder);
Plan plan(const QList<Item> &notes, const QStringList &folders, const QSet<QString> &gists,
          const std::function<QStringList(const QString &)> &files);
} // namespace GistTrash

namespace Reminders {
struct Trigger {
    QDateTime at;
    bool weekdays = false;
};
QStringList available(const QDateTime &now);
Trigger trigger(const QString &option, const QDateTime &now);
QByteArray suggestionBody(const QString &title, const QString &text, const QDateTime &now);
QString parseSuggestion(const QByteArray &answer, const QStringList &options);
QDateTime nextWeekday(const QDateTime &after);
} // namespace Reminders
