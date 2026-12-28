// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#include "tasks.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>

#include <QRegularExpression>
#include <algorithm>

namespace {

const QRegularExpression &dueTag() {
    static const QRegularExpression pattern("^due:(\\d{4}-\\d{2}-\\d{2})(?:T(\\d{2}:\\d{2}))?\\z");
    return pattern;
}

} // namespace

QList<Todo> Tasks::scan(const QString &text, const QString &path) {
    static const QRegularExpression task("^[ \\t]*[-*+] \\[([ xX])\\] (.*)$", QRegularExpression::DotMatchesEverythingOption);
    QList<Todo> found;
    bool fenced = false;
    const QStringList lines = text.split('\n');
    for (int i = 0; i < lines.size(); ++i) {
        const QString trimmed = lines[i].trimmed();
        if (trimmed.startsWith("```") || trimmed.startsWith("~~~")) {
            fenced = !fenced;
            continue;
        }
        const auto match = task.match(lines[i]);
        if (fenced || !match.hasMatch()) continue;
        Todo todo;
        todo.path = path;
        todo.line = i;
        todo.raw = lines[i];
        todo.done = match.captured(1) != " ";
        QStringList words;
        for (const QString &word : match.captured(2).split(' ')) {
            if (const auto due = dueTag().match(word); due.hasMatch()) {
                todo.due = due.captured(1);
                todo.time = due.captured(2);
            } else {
                words << word;
            }
        }
        todo.text = words.join(' ');
        found << todo;
    }
    return found;
}

Tasks::Group Tasks::group(const Todo &todo, const QString &today) {
    if (todo.due.isEmpty()) return Undated;
    return todo.due < today ? Overdue : todo.due == today ? Today : Dated;
}

QList<Todo> Tasks::sorted(QList<Todo> todos, const QString &today) {
    std::stable_sort(todos.begin(), todos.end(), [&](const Todo &a, const Todo &b) {
        const Group x = group(a, today), y = group(b, today);
        return x != y ? x < y : a.when() < b.when();
    });
    return todos;
}

std::optional<QString> Tasks::toggled(const Todo &todo, const QString &text) {
    QStringList lines = text.split('\n');
    if (todo.line >= lines.size() || lines[todo.line] != todo.raw) return std::nullopt;
    const QString old = !todo.done ? "[ ]" : todo.raw.contains("[X]") ? "[X]" : "[x]";
    lines[todo.line].replace(todo.raw.indexOf(old), 3, todo.done ? "[ ]" : "[x]");
    return lines.join('\n');
}

QString GistTrash::gistFolder(const QString &folder) {
    const QStringList parts = folder.split('/');
    return parts.size() >= 2 && parts[0] == "Gists" && !parts[1].isEmpty() ? "Gists/" + parts[1] : QString();
}

GistTrash::Plan GistTrash::plan(const QList<Item> &notes, const QStringList &folders, const QSet<QString> &gists,
                                const std::function<QStringList(const QString &)> &files) {
    QSet<QString> asked;
    for (const QString &folder : folders) {
        if (folder == "Gists") asked.unite(gists);
        else if (gists.contains(folder)) asked << folder;
    }
    QMap<QString, QSet<QString>> direct;
    for (const Item &note : notes)
        if (gists.contains(note.folder)) direct[note.folder] << note.file;
    for (auto it = direct.cbegin(); it != direct.cend(); ++it) {
        const QStringList all = files(it.key());
        if (it.value().contains(QSet<QString>(all.begin(), all.end()))) asked << it.key();
    }
    Plan plan;
    plan.gists = asked.values();
    plan.gists.sort();
    for (const Item &note : notes)
        if (!asked.contains(gistFolder(note.folder))) plan.notes << note.id;
    for (const QString &folder : folders)
        if (folder == "Gists" ? asked.isEmpty() : !asked.contains(gistFolder(folder))) plan.folders << folder;
    return plan;
}

QStringList Reminders::available(const QDateTime &now) {
    QStringList options{"in1h", "in3h", "tonight", "tomorrowMorning", "everyWeekday"};
    if (now.time().hour() >= 19) options.removeAll("tonight");
    return options;
}

Reminders::Trigger Reminders::trigger(const QString &option, const QDateTime &now) {
    if (option == "in1h") return {now.addSecs(3600)};
    if (option == "in3h") return {now.addSecs(3 * 3600)};
    if (option == "tonight") return {QDateTime(now.date(), QTime(20, 0))};
    if (option == "tomorrowMorning") return {QDateTime(now.date().addDays(1), QTime(9, 0))};
    if (option == "everyWeekday") return {nextWeekday(now), true};
    return {};
}

QDateTime Reminders::nextWeekday(const QDateTime &after) {
    QDateTime next(after.date(), QTime(9, 0));
    while (next <= after || next.date().dayOfWeek() > 5) next = QDateTime(next.date().addDays(1), QTime(9, 0));
    return next;
}

QByteArray Reminders::suggestionBody(const QString &title, const QString &text, const QDateTime &now) {
    const QHash<QString, QString> criteria{
        {"in1h", "In one hour: something to pick up again very soon, today."},
        {"in3h", "In three hours: later today, still during the working day."},
        {"tonight", "Tonight at 8 PM: personal or after-work things for this evening."},
        {"tomorrowMorning", "Tomorrow at 9 AM: a task, errand or reading for the next day."},
        {"everyWeekday", "Every weekday at 9 AM: a recurring routine, checklist, standup or habit."}};
    QJsonObject choices{{"none", "None: nothing in the note hints at when to come back to it."}};
    for (const QString &option : available(now)) choices[option] = criteria.value(option);
    const QJsonObject question{{"type", "choice"}, {"criteria", choices},
        {"instructions", "The user wants a reminder to come back to the note in `note` (its `note.title` and `note.text`). It is now `now`, local time. Which reminder fits the note best?"}};
    return QJsonDocument(QJsonObject{{"state", QJsonObject{{"note", QJsonObject{{"title", title}, {"text", text.left(4000)}}}, {"now", QLocale::c().toString(now, "dddd HH:mm")}}},
                                     {"model", "jev-latest"}, {"questions", QJsonObject{{"reminder", question}}}}).toJson(QJsonDocument::Compact);
}

QString Reminders::parseSuggestion(const QByteArray &data, const QStringList &options) {
    const QJsonObject answer = QJsonDocument::fromJson(data).object().value("answers").toObject().value("reminder").toObject();
    const QString choice = answer.value("choice").toString();
    return options.contains(choice) && answer.value("probabilities").toObject().value(choice).toDouble() >= 0.5 ? choice : QString();
}
