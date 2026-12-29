// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#include "store.h"

#include "protonpass.h"
#include "secretguard.h"

#include <QClipboard>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QGuiApplication>
#include <QRegularExpression>
#include <algorithm>

#include "filerules.h"
#include "notetext.h"

namespace {

QString parentOf(const QString &path) {
    return path.contains('/') ? path.left(path.lastIndexOf('/')) : QString();
}

QString leaf(const QString &path) {
    return path.mid(path.lastIndexOf('/') + 1);
}

bool within(const QString &path, const QString &folder) {
    return path == folder || path.startsWith(folder + "/");
}

QString today() {
    return QDate::currentDate().toString("yyyy-MM-dd");
}

QString mark(const QString &text, const QString &query) {
    const qsizetype at = text.indexOf(query, 0, Qt::CaseInsensitive);
    if (query.isEmpty() || at < 0) return text.toHtmlEscaped();
    return text.left(at).toHtmlEscaped() + "<b>" + text.mid(at, query.size()).toHtmlEscaped() + "</b>" + text.mid(at + query.size()).toHtmlEscaped();
}

QString snippet(const QString &content, const QString &query) {
    const qsizetype at = content.indexOf(query, 0, Qt::CaseInsensitive);
    const qsizetype from = std::max<qsizetype>(0, at - 40), to = std::min(content.size(), at + query.size() + 40);
    QString text = content.mid(from, to - from).replace('\n', ' ');
    return (from > 0 ? "…" : "") + mark(text, query) + (to < content.size() ? "…" : "");
}

QString repoFor(const QString &root, const QString &folder) {
    const QString gist = GistTrash::gistFolder(folder);
    const QString path = gist.isEmpty() ? root : root + "/" + gist;
    return GitRepo(path).isRepo() ? path : QString();
}

QVariantMap snapshot(const GitSync &sync) {
    const SyncState state = sync.state();
    static const QStringList kinds{"off", "idle", "pending", "syncing", "held", "error", "conflict"};
    QVariantList held;
    const auto all = sync.held();
    for (auto it = all.cbegin(); it != all.cend(); ++it)
        for (const auto &verdict : it.value())
            held << QVariantMap{{"repo", it.key()}, {"path", verdict.path}, {"reasons", verdict.reasons}};
    QVariantMap repos, gists;
    const auto known = sync.knownGists();
    for (const auto &gist : known) gists.insert(gist.id, QVariantMap{{"name", gist.description}, {"public", gist.isPublic}});
    QString conflicted;
    for (const QString &repo : sync.repos()) {
        const SyncState one = sync.stateOf(repo);
        repos.insert(repo, kinds.value(one.kind));
        if (one.kind == SyncState::Conflict && conflicted.isEmpty()) conflicted = repo;
    }
    return {{"active", sync.active()}, {"state", kinds.value(state.kind)}, {"files", state.files}, {"message", state.message},
            {"lastSync", state.lastSync}, {"held", held}, {"guard", sync.guardStatus()}, {"repos", repos}, {"gists", gists}, {"conflicted", conflicted}};
}

} // namespace

template <typename Work, typename Then> void Store::onSync(Work work, Then then) {
    setBusy(1);
    QMetaObject::invokeMethod(m_sync, [this, work, then] {
        auto result = work(*m_sync);
        QMetaObject::invokeMethod(this, [this, then, result] {
            setBusy(-1);
            then(result);
        });
    });
}

template <typename Work, typename Then> void Store::inBackground(Work work, Then then) {
    setBusy(1);
    m_pool.start([this, work, then] {
        auto result = work();
        QMetaObject::invokeMethod(this, [this, then, result] {
            setBusy(-1);
            then(result);
        });
    });
}

void Store::setBusy(int change) {
    m_busy += change;
    emit busyChanged();
}

Store::Store(Settings *settings, Keyring *keyring, IdeBridge *bridge, QObject *parent)
    : QObject(parent), m_settings(settings), m_keyring(keyring), m_bridge(bridge), m_sync(new GitSync) {
    qRegisterMetaType<SyncOptions>();
    m_sync->scorer = SecretGuard::jev([keyring] {
        const auto stored = keyring->read("typesafe");
        return stored ? *stored : qEnvironmentVariable("TYPESAFE_API_KEY");
    });
    m_sync->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_sync, &QObject::deleteLater);
    connect(m_sync, &GitSync::stateChanged, m_sync, [this] {
        const QVariantMap state = snapshot(*m_sync);
        QMetaObject::invokeMethod(this, [this, state] { setSync(state); });
    }, Qt::DirectConnection);
    connect(m_sync, &GitSync::optionsChanged, this, [this](const SyncOptions &options) { m_settings->storeSyncOptions(options); });
    connect(m_sync, &GitSync::pullFinished, this, [this](bool changed) {
        if (changed) m_dirty.isEmpty() ? reload() : void(m_owesReload = true);
    });
    m_thread.start();

    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(1000);
    connect(&m_saveTimer, &QTimer::timeout, this, &Store::save);
    m_idleTimer.setSingleShot(true);
    connect(&m_idleTimer, &QTimer::timeout, this, &Store::lock);
    m_reminderTimer.setSingleShot(true);
    connect(&m_reminderTimer, &QTimer::timeout, this, [this] { checkReminders(); });
    connect(m_settings, &Settings::edited, this, [this](const QString &key) {
        if (key == "sortBy" || key == "sortAscending" || key == "tagLabels") refresh();
        static const QStringList syncing{"syncEnabled", "syncAccount", "syncDebounce", "syncTemplate", "syncOnQuit", "syncGists",
                                         "gistAutoPush", "gistDebounce", "guardEnabled", "hiddenGists", "allowedHashes"};
        if (!syncing.contains(key)) return;
        const SyncOptions options = m_settings->syncOptions();
        QMetaObject::invokeMethod(m_sync, [this, options] { m_sync->setOptions(options); });
    });
}

Store::~Store() {
    m_pool.waitForDone();
    m_thread.quit();
    m_thread.wait();
}

void Store::saveOrCopy() {
    emit flushEditor();
    save();
    for (const QString &id : m_dirty.values()) {
        const Note *note = find(id);
        if (!note) continue;
        const Note mine = *note;
        if (mine.encrypted || mine.isGist()) {
            m_outside = id;
            resolveOutsideChange(true);
        } else {
            createNote(mine.folder, mine.content);
        }
    }
    m_dirty.clear();
    m_outside.clear();
}

void Store::quit() {
    saveOrCopy();
    QMetaObject::invokeMethod(m_sync, [this] { m_sync->flush(); }, Qt::BlockingQueuedConnection);
}

Note *Store::find(const QString &id) {
    for (Note &note : m_notes)
        if (note.id == id) return &note;
    return nullptr;
}

const Note *Store::find(const QString &id) const {
    return const_cast<Store *>(this)->find(id);
}

void Store::complain(const QString &text) {
    emit toast(text, true);
}

void Store::setProblem(const QString &text) {
    if (m_problem == text) return;
    m_problem = text;
    emit problemChanged();
}

void Store::openRoot(const QString &path) {
    if (m_vault) saveOrCopy();
    m_vault = std::make_unique<Vault>(path);
    m_vault->crypto.unlocked = [this] { return unlocked(); };
    m_vault->crypto.decrypt = [this](const QByteArray &data, QString *why) -> std::optional<QString> {
        if (!m_identity) return std::nullopt;
        Age::Error error;
        const auto plain = Age::decrypt(data, *m_identity, &error);
        touchKey();
        if (plain)
            if (const auto text = FileRules::decodeUtf8(*plain)) return text;
        if (why) *why = error == Age::Error::NoMatchingRecipient ? tr("This note is encrypted to a different key")
                      : error == Age::Error::BadHeaderMac ? tr("This file was changed after it was encrypted")
                      : error == Age::Error::NotAgeFile ? tr("This file is not an age file")
                      : error == Age::Error::UnsupportedVersion ? tr("This file uses an age version EdgeMark cannot read")
                      : tr("This file is damaged or was cut short");
        return std::nullopt;
    };
    m_vault->crypto.encrypt = [this](const QString &text) -> std::optional<QByteArray> {
        const auto recipient = Age::Recipient::parse(m_settings->value("recipient").toString());
        return recipient ? std::optional(Age::encrypt(text.toUtf8(), *recipient)) : std::nullopt;
    };
    m_vault->onActivity = [this](const QString &changed) {
        QMetaObject::invokeMethod(m_sync, [this, changed] { m_sync->noteActivity(changed); });
    };
    m_open.clear();
    m_folder.clear();
    clearSelection();
    setProblem(m_vault->open() ? QString() : m_vault->error());
    load();
    const QDateTime cutoff = QDateTime::currentDateTime().addDays(-60);
    bool purged = false;
    for (const Note &note : std::as_const(m_trashed))
        if (note.trashedAt < cutoff) purged = m_vault->removeTrashed(note) || purged;
    for (const TrashedFolder &folder : std::as_const(m_trashedFolders))
        if (folder.trashedAt < cutoff) purged = m_vault->removeTrashedFolder(folder) || purged;
    if (purged) load();
    go("home", "none");
    const SyncOptions options = m_settings->syncOptions();
    QMetaObject::invokeMethod(m_sync, [this, path, options] { m_sync->configure(path, options); });
    if (m_bridge) {
        m_bridge->stop();
        m_bridge->start(path);
    }
    scheduleReminders();
}

void Store::load() {
    if (!m_problem.isEmpty()) {
        m_notes.clear();
        m_trashed.clear();
        m_trashedFolders.clear();
    } else {
        m_notes = m_vault->loadNotes();
        m_trashed = m_vault->loadTrashedNotes();
        m_trashedFolders = m_vault->loadTrashedFolders();
    }
    m_diskChanged = false;
    settle();
    refresh();
}

void Store::reload() {
    if (!m_vault) return;
    emit flushEditor();
    if (!m_dirty.isEmpty()) {
        m_owesReload = true;
        checkDisk();
        return;
    }
    m_owesReload = false;
    const Note *open = find(m_open);
    const QString before = open ? open->content : QString();
    const bool wasLocked = open && open->locked;
    setProblem(m_vault->open() ? QString() : m_vault->error());
    load();
    if (m_open.isEmpty()) return;
    open = find(m_open);
    if (!open) closeNote();
    else if (open->content != before || open->locked != wasLocked) emit editorReload(open->content);
}

QByteArray Store::fingerprint() const {
    QStringList files;
    QDirIterator it(m_vault->root(), QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo info = it.nextFileInfo();
        files << info.filePath() + ":" + QString::number(info.lastModified().toMSecsSinceEpoch());
    }
    files.sort();
    return QCryptographicHash::hash(files.join('\n').toUtf8(), QCryptographicHash::Sha1);
}

void Store::noticeDisk() {
    m_diskChanged = m_diskChanged || fingerprint() != m_fingerprint;
}

void Store::settle() {
    if (!m_diskChanged) m_fingerprint = fingerprint();
}

void Store::checkDisk() {
    if (!m_vault || !m_problem.isEmpty()) return;
    for (const QString &id : std::as_const(m_dirty)) {
        const Note *note = find(id);
        if (!note || !m_vault->changedOutside(*note)) continue;
        m_outside = id;
        emit changedOutsideChanged();
        return;
    }
    noticeDisk();
    if (m_dirty.isEmpty() && m_diskChanged) reload();
}

void Store::resolveOutsideChange(bool keepMine) {
    Note *note = find(std::exchange(m_outside, QString()));
    emit changedOutsideChanged();
    if (!note) return;
    if (keepMine) {
        note->savedAt = m_vault->modifiedOnDisk(*note);
        m_dirty << note->id;
        save();
        return;
    }
    m_dirty.remove(note->id);
    if (const auto fresh = m_vault->reload(*note)) {
        *note = *fresh;
        if (note->id == m_open) emit editorReload(note->content);
    }
    refresh();
    save();
    if (m_owesReload && m_dirty.isEmpty()) reload();
}

void Store::shown() {
    emit flushEditor();
    save();
    checkDisk();
    QMetaObject::invokeMethod(m_sync, [this] { m_sync->pullAll(); });
}

void Store::hidden() {
    emit flushEditor();
    save();
    QMetaObject::invokeMethod(m_sync, [this] { m_sync->noteActivity({}); });
}

void Store::go(const QString &page, const QString &direction) {
    m_page = page;
    m_direction = direction;
    refresh();
    emit pageChanged();
}

void Store::closeNote() {
    if (m_open.isEmpty()) return;
    emit flushEditor();
    save();
    const Note *left = find(m_open);
    const bool wasReadable = left && left->encrypted && !left->locked;
    m_open.clear();
    if (left) cleanImages(*left);
    emit noteChanged();
    if (wasReadable && m_settings->value("lockOnLeave").toBool()) lock();
}

void Store::goHome() {
    closeNote();
    m_folder.clear();
    clearSelection();
    go("home", "backward");
}

void Store::goBack() {
    if (m_page == "trash" || m_page == "todos") return go(m_before, "down");
    if (m_page == "note") {
        closeNote();
        return go(m_folder.isEmpty() ? "home" : "folder", "backward");
    }
    clearSelection();
    m_folder = parentOf(m_folder);
    go(m_folder.isEmpty() ? "home" : "folder", "backward");
}

void Store::openFolder(const QString &folder) {
    closeNote();
    clearSelection();
    m_folder = folder;
    go(folder.isEmpty() ? "home" : "folder", "forward");
}

void Store::openNote(const QString &id, bool fromSearch) {
    const Note *note = find(id);
    if (!note) return;
    const bool toEncrypted = note->encrypted;
    if (!m_open.isEmpty() && m_open != id) {
        emit flushEditor();
        save();
        const Note *left = find(m_open);
        if (left) cleanImages(*left);
        if (left && left->encrypted && !left->locked && !toEncrypted && m_settings->value("lockOnLeave").toBool()) {
            m_open.clear();
            lock();
        }
        note = find(id);
    }
    if (fromSearch) m_folder = listedFolder(*note);
    clearSelection();
    m_open = id;
    if (toEncrypted && unlocked()) touchKey();
    emit noteChanged();
    go("note", "forward");
}

void Store::openTrash() {
    if (m_page == "note") goBack();
    m_before = m_folder.isEmpty() ? "home" : "folder";
    clearSelection();
    refreshTrash();
    go("trash", "up");
}

void Store::openTodos() {
    if (m_page == "note") goBack();
    m_before = m_folder.isEmpty() ? "home" : "folder";
    clearSelection();
    refreshTodos();
    go("todos", "up");
}

void Store::openToday() {
    const QString title = today();
    for (const Note &note : std::as_const(m_notes))
        if (note.folder == "Journal" && note.title == title) return openNote(note.id, true);
    openNote(createNote("Journal", "# " + title + "\n"), true);
}

void Store::openTodo(const QString &path) {
    for (const Note &note : std::as_const(m_notes))
        if (note.diskPath() == path) return openNote(note.id, true);
}

QList<const Note *> Store::stepOrder() const {
    QList<const Note *> order;
    for (const Note &note : m_notes)
        if (listedFolder(note) == m_folder) order << &note;
    const bool byName = m_settings->value("sortBy") == "name", created = m_settings->value("sortBy") == "created";
    const bool ascending = m_settings->value("sortAscending").toBool();
    std::stable_sort(order.begin(), order.end(), [&](const Note *a, const Note *b) {
        return FileRules::precedes({a->title, created ? a->createdAt : a->modifiedAt}, {b->title, created ? b->createdAt : b->modifiedAt}, byName, ascending);
    });
    return order;
}

void Store::step(int direction) {
    if (m_page != "note") return;
    const auto order = stepOrder();
    const auto at = std::find_if(order.begin(), order.end(), [&](const Note *note) { return note->id == m_open; });
    const qsizetype next = at - order.begin() + direction;
    if (at == order.end() || next < 0 || next >= order.size()) return;
    openNote(order[next]->id);
    m_direction = direction > 0 ? "forward" : "backward";
    emit pageChanged();
}

QVariantMap Store::note() const {
    const Note *note = find(m_open);
    if (!note) return {};
    QVariantMap map = noteRow(*note);
    map["content"] = note->content;
    map["folderPath"] = m_vault->root() + (note->folder.isEmpty() ? QString() : "/" + note->folder);
    map["path"] = m_vault->root() + "/" + note->diskPath();
    map["plain"] = note->isPlainText();
    map["lockError"] = note->lockError;
    map["repo"] = repoOf(*note);
    if (note->isGist()) map["gistUrl"] = gistUrl(*note);
    map["hasImages"] = QDir(map["folderPath"].toString() + "/." + m_vault->assetFolders(*note).first()).exists();
    return map;
}

QString Store::gistUrl(const Note &note) const {
    const QString repo = repoOf(note);
    if (!m_gistUrls.contains(repo)) {
        const QString id = repo.isEmpty() ? QString() : Gists::idFromOrigin(GitRepo(repo).origin());
        m_gistUrls.insert(repo, id.isEmpty() ? QString() : "https://gist.github.com/" + id);
    }
    return m_gistUrls.value(repo);
}

QVariantMap Store::noteRow(const Note &note) const {
    const bool created = m_settings->value("sortBy") == "created";
    return {{"key", "note:" + note.id}, {"kind", "note"}, {"id", note.id}, {"title", note.title}, {"folder", note.folder},
            {"date", created ? note.createdAt : note.modifiedAt}, {"created", note.createdAt}, {"modified", note.modifiedAt},
            {"tags", note.tags}, {"encrypted", note.encrypted}, {"locked", note.locked}, {"gist", note.isGist()},
            {"type", note.isPlainText() ? FileRules::extension(note.title).toLower() : QString()}, {"typed", note.isPlainText()},
            {"reminder", hasReminder(note.id)}};
}

QVariantMap Store::folderRow(const QString &folder) const {
    int count = 0;
    QDateTime modified, created;
    for (const Note &note : m_notes) {
        if (!within(note.folder, folder)) continue;
        ++count;
        if (!modified.isValid() || note.modifiedAt > modified) modified = note.modifiedAt;
        if (!created.isValid() || note.createdAt < created) created = note.createdAt;
    }
    return {{"key", "folder:" + folder}, {"kind", "folder"}, {"path", folder}, {"title", leaf(folder)}, {"count", count},
            {"date", m_settings->value("sortBy") == "created" ? created : modified}, {"color", m_vault->sidecar().folderColors.value(folder)}};
}

QString Store::listedFolder(const Note &note) const {
    return m_singleGists.contains(note.folder) ? QStringLiteral("Gists") : note.folder;
}

void Store::refresh() {
    if (!m_vault) return;
    QStringList all = m_vault->folders();
    m_singleGists.clear();
    for (const QString &folder : std::as_const(all)) {
        if (parentOf(folder) != "Gists") continue;
        const auto notes = std::count_if(m_notes.begin(), m_notes.end(), [&](const Note &note) { return within(note.folder, folder); });
        const bool nested = std::any_of(all.begin(), all.end(), [&](const QString &other) { return parentOf(other) == folder; });
        if (notes == 1 && !nested) m_singleGists << folder;
    }
    m_folders = all;

    const bool byName = m_settings->value("sortBy") == "name", ascending = m_settings->value("sortAscending").toBool();
    QList<QVariantMap> rows;
    for (const QString &folder : std::as_const(all))
        if (parentOf(folder) == m_folder && !m_singleGists.contains(folder)) rows << folderRow(folder);
    std::stable_sort(rows.begin(), rows.end(), [&](const QVariantMap &a, const QVariantMap &b) {
        return FileRules::precedes({a["title"].toString(), a["date"].toDateTime()}, {b["title"].toString(), b["date"].toDateTime()}, byName, ascending);
    });
    for (const Note *note : stepOrder())
        if (m_tagFilter.isEmpty() || std::any_of(note->tags.begin(), note->tags.end(), [&](const QString &tag) { return m_tagFilter.contains(tag); }))
            rows << noteRow(*note);
    m_rows.setRows(rows);
    refreshTrash();
    refreshTodos();
    refreshSearch();
    emit foldersChanged();
    if (!m_open.isEmpty()) emit noteChanged();
}

void Store::refreshTrash() {
    QList<QVariantMap> rows;
    const QDateTime now = QDateTime::currentDateTime();
    auto add = [&](const QString &key, const QString &kind, const QString &title, const QString &from, const QDateTime &at, const QVariantMap &more) {
        const int days = int(at.daysTo(now));
        QVariantMap row{{"key", key}, {"kind", kind}, {"title", title}, {"from", from}, {"date", at}, {"days", days}, {"left", std::max(0, 60 - days)}};
        row.insert(more);
        rows << row;
    };
    for (const TrashedFolder &folder : std::as_const(m_trashedFolders)) {
        QStringList titles;
        for (const Note &note : folder.notes) titles << note.title;
        add("folder:" + folder.id, "folder", folder.name, parentOf(folder.originalPath), folder.trashedAt, {{"count", folder.notes.size()}, {"titles", titles}});
    }
    for (const Note &note : std::as_const(m_trashed))
        add("note:" + note.id, "note", note.title, note.folder, note.trashedAt, {{"locked", note.locked}, {"content", note.content}});
    std::stable_sort(rows.begin(), rows.end(), [](const QVariantMap &a, const QVariantMap &b) { return a["date"].toDateTime() > b["date"].toDateTime(); });
    m_trash.setRows(rows);
}

void Store::refreshTodos() {
    QList<Todo> open;
    QHash<QString, QString> titles;
    for (const Note &note : std::as_const(m_notes)) {
        if (note.encrypted || note.isGist()) continue;
        titles.insert(note.diskPath(), note.title);
        for (const Todo &todo : Tasks::scan(note.content, note.diskPath()))
            if (!todo.done) open << todo;
    }
    static const QStringList groups{"overdue", "today", "upcoming", "undated"};
    QList<QVariantMap> rows;
    const QString day = today();
    for (const Todo &todo : Tasks::sorted(open, day))
        rows << QVariantMap{{"key", todo.path + ":" + QString::number(todo.line)}, {"path", todo.path}, {"line", todo.line}, {"text", todo.text},
                            {"due", todo.due}, {"time", todo.time}, {"group", groups[Tasks::group(todo, day)]}, {"title", titles.value(todo.path)}};
    m_todos.setRows(rows);
}

void Store::search(const QString &query) {
    m_query = query.trimmed();
    refreshSearch();
}

void Store::refreshSearch() {
    QList<const Note *> notes;
    for (const Note &note : std::as_const(m_notes))
        if (m_tagFilter.isEmpty() || std::any_of(note.tags.begin(), note.tags.end(), [&](const QString &tag) { return m_tagFilter.contains(tag); }))
            notes << &note;
    std::stable_sort(notes.begin(), notes.end(), [](const Note *a, const Note *b) { return a->modifiedAt > b->modifiedAt; });
    QList<QVariantMap> rows;
    auto add = [&](const Note *note, const QString &section, const QString &title, const QString &detail) {
        QVariantMap row = noteRow(*note);
        row["key"] = section + ":" + note->id;
        row["section"] = section;
        row["html"] = title;
        row["detail"] = detail;
        rows << row;
    };
    for (const Note *note : std::as_const(notes))
        if (m_query.isEmpty()) add(note, m_tagFilter.isEmpty() ? "recent" : "tagged", note->title.toHtmlEscaped(), note->folder.toHtmlEscaped());
        else if (note->title.contains(m_query, Qt::CaseInsensitive)) add(note, "titles", mark(note->title, m_query), note->folder.toHtmlEscaped());
    if (!m_query.isEmpty())
        for (const Note *note : std::as_const(notes))
            if (note->content.contains(m_query, Qt::CaseInsensitive)) add(note, "content", note->title.toHtmlEscaped(), snippet(note->content, m_query));
    m_results.setRows(rows);
}

QStringList Store::folders() const {
    QStringList visible;
    for (const QString &folder : m_folders)
        if (!m_singleGists.contains(folder)) visible << folder;
    return visible;
}

QStringList Store::usedTags() const {
    QStringList used;
    for (const QString &tag : Vault::tagNames())
        if (std::any_of(m_notes.begin(), m_notes.end(), [&](const Note &note) { return note.tags.contains(tag); })) used << tag;
    return used;
}

void Store::setTagFilter(const QStringList &tags) {
    if (m_tagFilter == tags) return;
    m_tagFilter = tags;
    clearSelection();
    refresh();
    emit tagFilterChanged();
}

QVariantMap Store::selection() const {
    QVariantMap map;
    for (const QString &key : m_selection) map.insert(key, true);
    return map;
}

void Store::click(const QString &key, int modifiers, bool onIcon) {
    const bool shift = modifiers & Qt::ShiftModifier, control = modifiers & Qt::ControlModifier;
    const bool single = m_settings->value("singleClick").toBool();
    if (shift && !m_anchor.isEmpty()) {
        const QStringList order = m_rows.keys();
        const qsizetype a = order.indexOf(m_anchor), b = order.indexOf(key);
        if (a >= 0 && b >= 0) {
            m_selection = order.mid(std::min(a, b), std::abs(a - b) + 1);
            m_cursor = key;
            m_explicit = true;
            emit selectionChanged();
            return;
        }
    }
    if (control || onIcon || (single && selecting())) {
        if (!m_explicit && !control) m_selection.clear();
        if (!m_selection.removeOne(key)) m_selection << key;
        m_anchor = m_cursor = key;
        m_explicit = true;
        emit selectionChanged();
        return;
    }
    selectOnly(key);
    if (single) openSelected();
}

void Store::selectOnly(const QString &key) {
    m_selection = {key};
    m_anchor = m_cursor = key;
    m_explicit = false;
    emit selectionChanged();
}

void Store::selectKeys(const QStringList &keys) {
    m_selection = keys;
    m_explicit = true;
    emit selectionChanged();
}

void Store::selectAll() {
    const QStringList order = m_rows.keys();
    if (order.isEmpty()) return;
    m_anchor = order.first();
    m_cursor = order.last();
    selectKeys(order);
}

void Store::clearSelection() {
    m_selection.clear();
    m_anchor.clear();
    m_cursor.clear();
    m_explicit = false;
    emit selectionChanged();
}

bool Store::moveCursor(int direction, bool extend) {
    const QStringList order = m_rows.keys();
    if (order.isEmpty()) return false;
    const qsizetype at = order.indexOf(m_cursor);
    const qsizetype next = at < 0 ? (direction > 0 ? 0 : order.size() - 1) : std::clamp<qsizetype>(at + direction, 0, order.size() - 1);
    if (!extend || at < 0) {
        selectOnly(order[next]);
        return true;
    }
    const qsizetype anchor = std::max<qsizetype>(0, order.indexOf(m_anchor));
    m_selection = order.mid(std::min(anchor, next), std::abs(anchor - next) + 1);
    m_cursor = order[next];
    m_explicit = true;
    emit selectionChanged();
    return true;
}

bool Store::openSelected() {
    if (m_selection.size() != 1) return false;
    const QString key = m_selection.first();
    isFolderKey(key) ? openFolder(nameIn(key)) : openNote(nameIn(key));
    return true;
}

QString Store::selectedPaths() const {
    QStringList paths;
    for (const QString &key : m_rows.keys())
        if (m_selection.contains(key)) paths << pathOf(key);
    return paths.join('\n');
}

QString Store::pathOf(const QString &key) const {
    if (isFolderKey(key)) return m_vault->root() + "/" + nameIn(key);
    const Note *note = find(nameIn(key));
    return note ? m_vault->root() + "/" + note->diskPath() : QString();
}

QString Store::contentOf(const QString &id) const {
    const Note *note = find(id);
    return note ? note->content : QString();
}

bool Store::titleTaken(const QString &title, const QString &folder, const QString &exceptId) const {
    const QString name = NoteText::sanitizeForFilename(title);
    return std::any_of(m_notes.begin(), m_notes.end(), [&](const Note &note) {
        return note.id != exceptId && note.folder == folder && !note.isPlainText()
            && (note.title.compare(title, Qt::CaseInsensitive) == 0 || FileRules::stem(note.diskName()).compare(name, Qt::CaseInsensitive) == 0);
    });
}

QString Store::createNote(const QString &folder, const QString &text) {
    if (!m_problem.isEmpty()) {
        complain(m_problem);
        return {};
    }
    noticeDisk();
    Note note;
    note.id = Vault::newId();
    note.folder = m_singleGists.contains(folder) ? QStringLiteral("Gists") : folder;
    note.createdAt = note.modifiedAt = QDateTime::currentDateTimeUtc();
    const QString base = text.isEmpty() ? tr("Untitled") : NoteText::title(text);
    note.title = base;
    for (int n = 2; titleTaken(note.title, note.folder, {}); ++n) note.title = base + " " + QString::number(n);
    note.content = text.isEmpty() ? "# " + note.title + "\n\n" : text;
    if (note.title != base && !text.isEmpty()) note.content = NoteText::withTitle(text, note.title);
    if (note.isGist()) note.title = NoteText::sanitizeForFilename(note.title) + ".md";
    if (!m_vault->write(note)) {
        complain(tr("The note couldn't be created: %1").arg(m_vault->error()));
        return {};
    }
    m_notes << note;
    settle();
    refresh();
    return note.id;
}

void Store::markDirty(const QString &id) {
    m_dirty << id;
    m_saveTimer.start();
}

void Store::edit(const QString &id, const QString &content) {
    Note *note = find(id);
    if (!note || note->locked || note->content == content) return;
    note->content = content;
    note->modifiedAt = QDateTime::currentDateTimeUtc();
    if (!note->isGist() && NoteText::firstLine(content).startsWith('#')) note->title = NoteText::title(content);
    if (note->encrypted) touchKey();
    markDirty(id);
    if (id == m_open) emit noteChanged();
}

bool Store::writeOne(Note &note) {
    if (m_vault->changedOutside(note)) {
        m_outside = note.id;
        emit changedOutsideChanged();
        return false;
    }
    const QString before = note.content;
    if (!m_vault->write(note)) {
        complain(tr("%1 couldn't be saved: %2").arg(note.title, m_vault->error()));
        return false;
    }
    if (note.content != before && note.id == m_open) emit editorReload(note.content);
    if (note.id != m_open) cleanImages(note);
    return true;
}

void Store::cleanImages(const Note &note) {
    if (note.isGist() || m_dirty.contains(note.id) || std::any_of(m_notes.cbegin(), m_notes.cend(), [](const Note &other) { return other.locked; })) return;
    QStringList others;
    for (const Note &other : std::as_const(m_notes))
        if (other.id != note.id) others << other.content;
    if (qobject_cast<QGuiApplication *>(QCoreApplication::instance()) && QGuiApplication::clipboard()->ownsClipboard()) others << QGuiApplication::clipboard()->text();
    m_vault->cleanImages(note, others);
}

void Store::save() {
    m_saveTimer.stop();
    if (!m_vault) return;
    noticeDisk();
    if (m_dirty.isEmpty() || !m_outside.isEmpty()) return;
    for (const QString &id : m_dirty.values())
        if (Note *note = find(id); !note || writeOne(*note)) m_dirty.remove(id);
    settle();
    refresh();
    if (m_owesReload && m_dirty.isEmpty()) reload();
}

bool Store::folderExists(const QString &path) const {
    return std::any_of(m_folders.begin(), m_folders.end(), [&](const QString &folder) { return folder.compare(path, Qt::CaseInsensitive) == 0; });
}

bool Store::nameTaken(const QString &key, const QString &typed) const {
    const QString name = typed.trimmed();
    if (key.isEmpty() || isFolderKey(key)) {
        const QString old = nameIn(key), parent = key.isEmpty() ? m_folder : parentOf(old);
        const QString path = parent.isEmpty() ? name : parent + "/" + name;
        return path.compare(old, Qt::CaseInsensitive) != 0 && folderExists(path);
    }
    const Note *note = find(nameIn(key));
    if (!note) return false;
    if (!note->isGist()) return titleTaken(name, note->folder, note->id);
    const QString file = FileRules::renamedGistFile(name, FileRules::extension(note->title)) + (note->encrypted ? ".age" : "");
    return file != note->diskName() && QFileInfo::exists(m_vault->root() + "/" + note->folder + "/" + file);
}

bool Store::rename(const QString &key, const QString &typed) {
    const QString name = typed.trimmed();
    if (name.isEmpty() || nameTaken(key, name)) return false;
    if (isFolderKey(key)) {
        const QString old = nameIn(key), parent = parentOf(old), path = parent.isEmpty() ? name : parent + "/" + name;
        if (path == old) return true;
        if (name.contains('/') || name.startsWith('.')) return false;
        save();
        if (!m_vault->renameFolder(old, path)) {
            complain(m_vault->error());
            return false;
        }
        for (Note &note : m_notes)
            if (within(note.folder, old)) note.folder = path + note.folder.mid(old.size());
        if (within(m_folder, old)) m_folder = path + m_folder.mid(old.size());
        clearSelection();
        settle();
        refresh();
        emit pageChanged();
        return true;
    }
    save();
    if (!m_outside.isEmpty()) return false;
    Note *note = find(nameIn(key));
    if (!note || note->locked) return false;
    if (note->isGist()) {
        const QString old = note->title, plain = FileRules::renamedGistFile(name, FileRules::extension(old));
        if (plain.isEmpty()) return false;
        if (plain == old) return true;
        if (!m_vault->renameGistFile(*note, note->encrypted ? plain + ".age" : plain)) {
            complain(m_vault->error());
            return false;
        }
        const QString heading = "# " + FileRules::withoutExtension(old);
        if (!note->isPlainText() && note->content.startsWith(heading) && (note->content.size() == heading.size() || note->content[heading.size()] == '\n' || note->content[heading.size()] == '\r')) {
            note->content = "# " + FileRules::withoutExtension(plain) + note->content.mid(heading.size());
            markDirty(note->id);
            if (note->id == m_open) emit editorReload(note->content);
        }
    } else {
        if (name == note->title) return true;
        note->title = name;
        note->modifiedAt = QDateTime::currentDateTimeUtc();
        note->content = NoteText::withTitle(note->content, name);
        markDirty(note->id);
        if (note->id == m_open) emit editorReload(note->content);
    }
    save();
    refresh();
    return true;
}

void Store::toggleTag(const QString &tag, const QStringList &keys) {
    const bool all = tagState(tag, keys) == "on";
    for (const QString &key : keys) {
        Note *note = find(nameIn(key));
        if (!note || isFolderKey(key) || note->locked || note->tags.contains(tag) != all) continue;
        if (all) note->tags.removeAll(tag);
        else note->tags << tag;
        note->modifiedAt = QDateTime::currentDateTimeUtc();
        m_dirty << note->id;
    }
    save();
}

QString Store::tagState(const QString &tag, const QStringList &keys) const {
    int with = 0, total = 0;
    for (const QString &key : keys) {
        const Note *note = isFolderKey(key) ? nullptr : find(nameIn(key));
        if (!note || note->locked) continue;
        ++total;
        with += note->tags.contains(tag);
    }
    return with == 0 ? "off" : with == total ? "on" : "mixed";
}

bool Store::canHold(const Note &note, const QString &folder) const {
    return !note.isPlainText() || Vault::isGistFolder(folder);
}

bool Store::canMove(const QString &key, const QString &folder) const {
    if (isFolderKey(key)) {
        const QString path = nameIn(key);
        return !within(folder, path) && parentOf(path) != folder;
    }
    const Note *note = find(nameIn(key));
    return note && note->folder != folder && canHold(*note, folder);
}

void Store::moveTo(const QStringList &keys, const QString &folder) {
    emit flushEditor();
    save();
    if (!m_outside.isEmpty()) return;
    for (const QString &key : keys) {
        if (!canMove(key, folder)) continue;
        if (!moveNow({key, folder}, {})) m_moves << PendingMove{key, folder};
    }
    clearSelection();
    settle();
    refresh();
    emit conflictChanged();
}

bool Store::moveNow(const PendingMove &move, const QString &answer) {
    if (isFolderKey(move.key)) {
        const QString old = nameIn(move.key), name = leaf(old);
        QString path = move.folder.isEmpty() ? name : move.folder + "/" + name;
        if (folderExists(path)) {
            if (answer.isEmpty()) return false;
            const bool holdsIt = within(old, path);
            if (answer == "both" || holdsIt) path = (move.folder.isEmpty() ? QString() : move.folder + "/") + unusedFolderName(move.folder, name);
            if (answer == "replace" && !holdsIt) {
                if (!m_vault->trashFolder(path)) {
                    complain(m_vault->error());
                    return true;
                }
                m_notes.removeIf([&](const Note &note) { return within(note.folder, path); });
                m_trashedFolders = m_vault->loadTrashedFolders();
            }
        }
        if (!m_vault->renameFolder(old, path)) {
            complain(m_vault->error());
            return true;
        }
        for (Note &note : m_notes)
            if (within(note.folder, old)) note.folder = path + note.folder.mid(old.size());
        if (within(m_folder, old)) m_folder = path + m_folder.mid(old.size());
        return true;
    }
    Note *note = find(nameIn(move.key));
    if (!note) return true;
    const QString target = m_vault->root() + "/" + (move.folder.isEmpty() ? QString() : move.folder + "/") + note->diskName();
    QString name;
    if (QFileInfo::exists(target)) {
        if (answer.isEmpty()) return false;
        if (answer == "replace") {
            const auto existing = std::find_if(m_notes.begin(), m_notes.end(), [&](const Note &other) { return other.folder == move.folder && other.diskName() == note->diskName(); });
            if (existing == m_notes.end()) {
                complain(tr("%1 is in the way and isn't a note, so nothing was moved").arg(note->diskName()));
                return true;
            }
            const QString id = note->id;
            if (!m_vault->trash(*existing)) {
                complain(m_vault->error());
                return true;
            }
            m_trashed << *existing;
            m_notes.erase(existing);
            note = find(id);
        } else if (note->isGist()) {
            name = m_vault->unusedName(note->diskName(), move.folder);
        } else {
            const QString base = note->title;
            for (int n = 2; titleTaken(note->title, move.folder, note->id); ++n) note->title = base + " " + QString::number(n);
            if (!note->locked) note->content = NoteText::withTitle(note->content, note->title);
            name = m_vault->unusedName(note->filename(), move.folder);
            m_dirty << note->id;
        }
    }
    const bool leavesGist = note->isGist() && !Vault::isGistFolder(move.folder);
    const bool entersGist = !note->isGist() && Vault::isGistFolder(move.folder);
    if (!m_vault->move(*note, move.folder, name)) {
        complain(m_vault->error());
        return true;
    }
    if (entersGist) note->title = FileRules::plainName(note->diskName());
    if (leavesGist) note->title = note->locked ? FileRules::stem(note->diskName()) : NoteText::title(note->content);
    return true;
}

QVariantMap Store::conflict() const {
    if (m_moves.isEmpty()) return {};
    const PendingMove move = m_moves.first();
    const Note *note = isFolderKey(move.key) ? nullptr : find(nameIn(move.key));
    return {{"kind", isFolderKey(move.key) ? "folder" : "note"}, {"name", note ? note->title : leaf(nameIn(move.key))},
            {"folder", move.folder}, {"count", m_moves.size()}};
}

void Store::resolveConflict(const QString &answer, bool all) {
    do {
        if (m_moves.isEmpty()) break;
        const PendingMove move = m_moves.takeFirst();
        if (answer != "skip") moveNow(move, answer);
    } while (all);
    save();
    settle();
    refresh();
    emit conflictChanged();
}

QString Store::unusedFolderName(const QString &parent, const QString &base) const {
    QString name = base;
    for (int n = 2; folderExists(parent.isEmpty() ? name : parent + "/" + name); ++n) name = base + " " + QString::number(n);
    return name;
}

bool Store::createFolder(const QString &parent, const QString &typed) {
    const QString name = typed.trimmed(), path = parent.isEmpty() ? name : parent + "/" + name;
    if (name.isEmpty() || name.startsWith('.') || name.contains('/') || folderExists(path)) return false;
    if (!m_vault->createFolder(path)) {
        complain(m_vault->error());
        return false;
    }
    refresh();
    return true;
}

bool Store::groupNotes(const QString &first, const QString &second, const QString &name) {
    const Note *note = find(nameIn(first));
    const Note *other = find(nameIn(second));
    if (!note || !other || note->folder != other->folder) return false;
    const QString parent = note->folder, folder = parent.isEmpty() ? name.trimmed() : parent + "/" + name.trimmed();
    if (!createFolder(parent, name)) return false;
    moveTo({first, second}, folder);
    selectOnly("folder:" + folder);
    return true;
}

void Store::setFolderColor(const QString &folder, const QString &color) {
    if (color.isEmpty()) m_vault->sidecar().folderColors.remove(folder);
    else m_vault->sidecar().folderColors.insert(folder, color);
    QString why;
    if (!m_vault->sidecar().save(&why)) complain(why);
    refresh();
}

QString Store::saveImage(const QByteArray &data, const QString &extension) {
    Note *note = find(m_open);
    if (!note || note->locked) return {};
    save();
    const auto image = m_vault->saveImage(data, extension, *note);
    if (!image) complain(m_vault->error());
    settle();
    return image.value_or(QString());
}

void Store::trashItems(const QStringList &keys) {
    emit flushEditor();
    save();
    if (!m_outside.isEmpty()) return;
    QList<GistTrash::Item> notes;
    QStringList folders;
    for (const QString &key : keys) {
        if (isFolderKey(key)) folders << nameIn(key);
        else if (const Note *note = find(nameIn(key))) notes << GistTrash::Item{note->id, note->folder, note->diskName()};
    }
    QSet<QString> clones;
    QHash<QString, QString> ids;
    const QDir gists(m_vault->root() + "/Gists");
    for (const QString &name : gists.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        if (const GitRepo repo(gists.filePath(name)); repo.isRepo())
            if (const QString id = Gists::idFromOrigin(repo.origin()); !id.isEmpty()) {
                clones << "Gists/" + name;
                ids["Gists/" + name] = id;
            }
    m_gistPlan = GistTrash::plan(notes, folders, clones, [this](const QString &folder) { return QDir(m_vault->root() + "/" + folder).entryList(QDir::Files); });
    if (m_gistPlan.gists.isEmpty()) return trashPlanned(m_gistPlan);
    QStringList names;
    const QVariantMap known = m_syncState["gists"].toMap();
    for (const QString &gist : std::as_const(m_gistPlan.gists)) {
        const QVariantMap about = known.value(ids.value(gist)).toMap();
        const QString name = about["name"].toString().trimmed();
        names << (name.isEmpty() ? leaf(gist) : name) + (about.isEmpty() ? QString() : " (" + (about["public"].toBool() ? tr("Public gist") : tr("Secret gist")) + ")");
    }
    emit gistTrashAsked(names);
}

void Store::trashPlanned(const GistTrash::Plan &plan) {
    for (const QString &id : plan.notes) {
        Note *note = find(id);
        if (!note) continue;
        if (id == m_open) goBack();
        note = find(id);
        if (!m_vault->trash(*note)) {
            complain(m_vault->error());
            continue;
        }
        m_dirty.remove(id);
        cancelReminder(id);
        m_trashed << *note;
        m_notes.removeIf([&](const Note &other) { return other.id == id; });
    }
    for (const QString &folder : plan.folders) {
        const Note *open = find(m_open);
        if (open && within(open->folder, folder)) goBack();
        if (!m_vault->trashFolder(folder)) {
            complain(m_vault->error());
            continue;
        }
        for (const Note &note : std::as_const(m_notes))
            if (within(note.folder, folder)) cancelReminder(note.id);
        m_notes.removeIf([&](const Note &note) { return within(note.folder, folder); });
        if (within(m_folder, folder)) {
            m_folder = parentOf(folder);
            go(m_folder.isEmpty() ? "home" : "folder", "backward");
        }
        m_trashedFolders = m_vault->loadTrashedFolders();
    }
    clearSelection();
    settle();
    refresh();
}

void Store::forgetFolder(const QString &folder) {
    const Note *open = find(m_open);
    if (open && within(open->folder, folder)) {
        m_open.clear();
        emit noteChanged();
        go(m_folder.isEmpty() ? "home" : "folder", "backward");
    }
    for (const Note &note : std::as_const(m_notes)) {
        if (!within(note.folder, folder)) continue;
        m_dirty.remove(note.id);
        cancelReminder(note.id);
        m_vault->sidecar().notes.remove(note.id);
    }
    m_vault->sidecar().removeFolder(folder);
    m_vault->sidecar().save();
    m_notes.removeIf([&](const Note &note) { return within(note.folder, folder); });
    if (within(m_folder, folder)) {
        m_folder = parentOf(folder);
        go(m_folder.isEmpty() ? "home" : "folder", "backward");
    }
}

void Store::answerGistTrash(const QString &answer) {
    const GistTrash::Plan plan = std::exchange(m_gistPlan, {});
    if (answer != "github" && answer != "here") return;
    const QString root = m_vault->root();
    onSync([plan, answer, root](GitSync &sync) {
        QList<std::pair<QString, QString>> outcomes;
        for (const QString &gist : plan.gists)
            outcomes << std::pair(gist, answer == "github" ? sync.deleteGist(root + "/" + gist) : sync.hideGist(root + "/" + gist));
        return outcomes;
    }, [this, plan, answer](const QList<std::pair<QString, QString>> &outcomes) {
        int done = 0;
        for (const auto &[gist, error] : outcomes) {
            if (!error.isEmpty()) {
                complain(tr("The gist couldn't be removed: %1").arg(error));
                continue;
            }
            forgetFolder(gist);
            ++done;
        }
        trashPlanned(plan);
        if (done && answer == "github") emit toast(tr("%Ln gists deleted", "", done), false);
    });
}

void Store::restore(const QString &key) {
    const QString id = nameIn(key);
    if (isFolderKey(key)) {
        const auto folder = std::find_if(m_trashedFolders.begin(), m_trashedFolders.end(), [&](const TrashedFolder &f) { return f.id == id; });
        if (folder == m_trashedFolders.end()) return;
        if (!m_vault->restoreFolder(*folder)) return complain(m_vault->error());
        return load();
    }
    const auto note = std::find_if(m_trashed.begin(), m_trashed.end(), [&](const Note &n) { return n.id == id; });
    if (note == m_trashed.end()) return;
    if (!m_vault->restore(*note)) return complain(m_vault->error());
    load();
}

void Store::removeForever(const QString &key) {
    const QString id = nameIn(key);
    for (const TrashedFolder &folder : std::as_const(m_trashedFolders))
        if (isFolderKey(key) && folder.id == id && !m_vault->removeTrashedFolder(folder)) complain(m_vault->error());
    for (const Note &note : std::as_const(m_trashed))
        if (!isFolderKey(key) && note.id == id && !m_vault->removeTrashed(note)) complain(m_vault->error());
}

void Store::deleteForever(const QString &key) {
    removeForever(key);
    load();
}

void Store::emptyTrash() {
    for (const QString &key : m_trash.keys()) removeForever(key);
    load();
}

QVariantMap Store::peek(const QString &key) const {
    if (isFolderKey(key)) {
        QStringList lines;
        const QString folder = nameIn(key);
        for (const QString &other : m_folders)
            if (parentOf(other) == folder && !m_singleGists.contains(other)) lines << leaf(other) + "/";
        for (const Note &note : m_notes)
            if (listedFolder(note) == folder) lines << note.title;
        return {{"title", leaf(folder)}, {"folder", true}, {"content", lines.join('\n')}};
    }
    const Note *note = find(nameIn(key));
    if (!note) return {};
    return {{"title", note->title}, {"folder", false}, {"locked", note->locked}, {"content", note->content.left(20000)}, {"plain", note->isPlainText()},
            {"folderPath", m_vault->root() + (note->folder.isEmpty() ? QString() : "/" + note->folder)}};
}

void Store::tick(const QString &path, int line) {
    for (Note &note : m_notes) {
        if (note.diskPath() != path) continue;
        for (const Todo &todo : Tasks::scan(note.content, path)) {
            if (todo.line != line) continue;
            if (const auto text = Tasks::toggled(todo, note.content)) edit(note.id, *text);
            return save();
        }
    }
}

QString Store::plainText(const QString &markdown) const {
    static const QList<std::pair<QRegularExpression, QString>> rules = [] {
        QList<std::pair<QRegularExpression, QString>> list;
        const QList<std::pair<QString, QString>> patterns{
            {"^```[^\\n]*$", ""}, {"^#{1,6}\\s+", ""}, {"\\*{3}([^*]+)\\*{3}", "\\1"}, {"_{3}([^_]+)_{3}", "\\1"},
            {"\\*{2}([^*]+)\\*{2}", "\\1"}, {"_{2}([^_]+)_{2}", "\\1"}, {"\\*([^*\\n]+)\\*", "\\1"}, {"(?<=\\s|^)_([^_]+)_(?=\\s|$)", "\\1"},
            {"~~([^~]+)~~", "\\1"}, {"!\\[([^\\]]*)\\]\\([^)]+\\)", "\\1"}, {"\\[([^\\]]+)\\]\\([^)]+\\)", "\\1"}, {"`([^`]+)`", "\\1"},
            {"^>\\s?", ""}, {"^[-*_]{3,}\\s*$", ""}, {"^\\s*[-*+]\\s+\\[[ xX]\\]\\s", ""}, {"^\\s*[-*+]\\s+", ""},
            {"^\\s*\\d+\\.\\s+", ""}, {"\\n{3,}", "\n\n"}};
        for (const auto &[pattern, with] : patterns) list << std::pair(QRegularExpression(pattern, QRegularExpression::MultilineOption), with);
        return list;
    }();
    QString text = markdown;
    for (const auto &[pattern, with] : rules) text.replace(pattern, with);
    return text.trimmed();
}

QString Store::repoOf(const Note &note) const {
    return repoFor(m_vault->root(), note.folder);
}

void Store::loadHistory() {
    m_history.clear();
    m_versions.setRows({});
    emit flushEditor();
    save();
    const Note *note = find(m_open);
    if (!note) return;
    m_historyRepo = repoOf(*note);
    if (m_historyRepo.isEmpty()) return;
    const QString repo = m_historyRepo, id = m_open, file = GitRepo::resolve(m_vault->root() + "/" + note->diskPath()).mid(GitRepo(repo).path().size() + 1);
    inBackground([repo, file] { return GitRepo(repo).history(file); }, [this, id](const QList<GitRepo::Version> &history) {
        if (id != m_open) return;
        m_history = history;
        QList<QVariantMap> rows;
        for (const auto &version : history)
            rows << QVariantMap{{"key", version.commit}, {"date", version.date}, {"subject", version.subject}, {"commit", version.commit.left(7)}, {"path", version.path}};
        m_versions.setRows(rows);
    });
}

void Store::showVersion(int index) {
    if (index < 0 || index >= m_history.size()) return;
    const auto version = m_history[index];
    const bool first = index + 1 >= m_history.size();
    const auto older = first ? version : m_history[index + 1];
    const QString repo = m_historyRepo;
    const auto identity = m_identity;
    inBackground([=] {
        auto read = [&](const GitRepo::Version &v) -> QString {
            const QByteArray data = GitRepo(repo).contentAt(v).value_or(QByteArray());
            if (!FileRules::isEncrypted(v.path)) return QString::fromUtf8(data);
            const auto plain = identity ? Age::decrypt(data, *identity) : std::nullopt;
            return plain ? FileRules::extractTags(QString::fromUtf8(*plain)).text : QString();
        };
        const QStringList now = read(version).split('\n'), before = first ? QStringList() : read(older).split('\n');
        qsizetype head = 0, tail = 0;
        const qsizetype shorter = std::min(now.size(), before.size());
        while (head < shorter && now[head] == before[head]) ++head;
        while (tail < shorter - head && now[now.size() - 1 - tail] == before[before.size() - 1 - tail]) ++tail;
        const QStringList a = before.mid(head, before.size() - head - tail), b = now.mid(head, now.size() - head - tail);
        QVariantList lines;
        auto add = [&](const QString &type, const QString &text) { lines << QVariantMap{{"type", type}, {"text", text}}; };
        for (qsizetype i = 0; i < head; ++i) add("same", now[i]);
        if (a.size() * b.size() > 4000000) {
            for (const QString &line : a) add("removed", line);
            for (const QString &line : b) add("added", line);
        } else {
            QList<QList<int>> common(a.size() + 1, QList<int>(b.size() + 1, 0));
            for (qsizetype i = a.size() - 1; i >= 0; --i)
                for (qsizetype j = b.size() - 1; j >= 0; --j)
                    common[i][j] = a[i] == b[j] ? common[i + 1][j + 1] + 1 : std::max(common[i + 1][j], common[i][j + 1]);
            for (qsizetype i = 0, j = 0; i < a.size() || j < b.size();) {
                if (i < a.size() && j < b.size() && a[i] == b[j]) add("same", a[i++]), ++j;
                else if (i < a.size() && (j == b.size() || common[i + 1][j] >= common[i][j + 1])) add("removed", a[i++]);
                else add("added", b[j++]);
            }
        }
        for (qsizetype i = now.size() - tail; i < now.size(); ++i) add("same", now[i]);
        return lines;
    }, [this, index](const QVariantList &lines) { emit versionShown(index, lines); });
}

void Store::restoreVersion(int index) {
    if (index < 0 || index >= m_history.size()) return;
    const auto version = m_history[index];
    const QString repo = m_historyRepo, id = m_open;
    inBackground([=] { return GitRepo(repo).contentAt(version); }, [this, id, version](const std::optional<QByteArray> &data) {
        std::optional<QString> text;
        if (data && FileRules::isEncrypted(version.path)) {
            const auto plain = m_identity ? Age::decrypt(*data, *m_identity) : std::nullopt;
            if (plain) text = FileRules::extractTags(QString::fromUtf8(*plain)).text;
        } else if (data) {
            text = FileRules::decodeUtf8(*data);
        }
        if (!text) return complain(tr("That version couldn't be read"));
        const Note *note = find(id);
        if (!note) return;
        edit(id, note->isGist() ? *text : NoteText::strippingLegacyFrontMatter(*text));
        save();
        if (const Note *restored = find(id); restored && id == m_open) emit editorReload(restored->content);
        emit toast(tr("Version restored"), false);
        loadHistory();
    });
}

void Store::setSync(const QVariantMap &state) {
    m_syncState = state;
    emit syncChanged();
}

void Store::syncNow() {
    emit flushEditor();
    save();
    onSync([](GitSync &sync) { sync.syncNow(); return true; }, [](bool) {});
}

void Store::updateGists() {
    if (busy()) return;
    emit flushEditor();
    save();
    onSync([](GitSync &sync) { return sync.updateGists(); }, [this](int found) {
        if (found < 0) return complain(tr("Your gists couldn't be listed on GitHub"));
        const QVariantMap repos = m_syncState["repos"].toMap();
        if (std::find(repos.begin(), repos.end(), QVariant("error")) != repos.end()) return;
        emit toast(found == 0 ? tr("Gists up to date, no new gists") : tr("%Ln new gists from GitHub", "", found), false);
    });
}

QString Store::gistLink(const QString &id) const {
    const Note *note = find(id);
    return note && note->isGist() ? gistUrl(*note) : QString();
}

void Store::pushOpenGist() {
    const Note *note = find(m_open);
    if (!note) return;
    emit flushEditor();
    save();
    const QString path = m_vault->root() + "/" + find(m_open)->diskPath();
    onSync([path](GitSync &sync) { sync.pushNow(path); return true; }, [](bool) {});
}

void Store::allowHeld(const QString &repo, const QString &path) {
    QMetaObject::invokeMethod(m_sync, [this, repo, path] { m_sync->allowHeld(repo, path); });
}

void Store::findAccounts() {
    inBackground([] { return Gists::accounts(); }, [this](const QStringList &accounts) {
        if (m_settings->value("syncAccount").toString().isEmpty() && accounts.size() == 1) m_settings->set("syncAccount", accounts.first());
        emit accountsFound(accounts);
    });
}

void Store::connectExisting(const QString &repo) {
    static const QRegularExpression pattern("^[A-Za-z0-9-]+/[A-Za-z0-9._-]+$");
    if (!pattern.match(repo.trimmed()).hasMatch()) return emit connected(tr("Write the repository as owner/name"));
    save();
    m_settings->set("syncEnabled", true);
    const SyncOptions options = m_settings->syncOptions();
    onSync([repo = repo.trimmed(), options](GitSync &sync) { sync.setOptions(options); return sync.connectExisting(repo); }, [this](const QString &error) {
        reload();
        if (error.isEmpty()) syncNow();
        emit connected(error);
    });
}

void Store::createRepo(const QString &name) {
    save();
    m_settings->set("syncEnabled", true);
    const SyncOptions options = m_settings->syncOptions();
    onSync([name = name.trimmed(), options](GitSync &sync) { sync.setOptions(options); return sync.createPrivateRepo(name); }, [this](const QString &error) {
        if (error.isEmpty()) syncNow();
        emit connected(error);
    });
}

void Store::unhideGist(const QString &id) {
    QStringList hidden = m_settings->value("hiddenGists").toStringList();
    hidden.removeAll(id);
    m_settings->set("hiddenGists", hidden);
    syncNow();
}

void Store::publish(const QString &id, bool isPublic, bool anyway) {
    emit flushEditor();
    save();
    const Note *note = find(id);
    if (!note || note->locked) return;
    const QString path = m_vault->root() + "/" + note->diskPath(), title = note->title;
    struct Outcome {
        QStringList reasons;
        QString error, directory;
    };
    onSync([=](GitSync &sync) {
        Outcome outcome;
        if (!anyway)
            for (const auto &verdict : sync.checkBeforePublish(path, isPublic)) outcome.reasons << verdict.reasons;
        if (outcome.reasons.isEmpty()) outcome.error = sync.publishGist(path, title, isPublic, &outcome.directory);
        return outcome;
    }, [this, id, isPublic, name = leaf(path)](const Outcome &outcome) {
        if (!outcome.reasons.isEmpty()) return emit publishHeld(id, isPublic, outcome.reasons);
        if (!outcome.error.isEmpty()) return complain(tr("Publishing failed: %1").arg(outcome.error));
        const QString folder = "Gists/" + leaf(outcome.directory);
        moveTo({"note:" + id}, folder);
        const Note *moved = find(id);
        if (!moved || moved->folder != folder) {
            complain(tr("The gist was created, but the note couldn't be moved into it"));
            return onSync([directory = outcome.directory, name](GitSync &) { return GitRepo(directory).git({"checkout", "--", name}).ok(); }, [this](bool) { reload(); });
        }
        if (m_page == "note") {
            m_folder = "Gists";
            go("note", "none");
        } else {
            openFolder("Gists");
        }
        selectOnly("note:" + id);
        const QString file = m_vault->root() + "/" + moved->diskPath();
        onSync([file](GitSync &sync) {
            const QString url = sync.gistUrl(file);
            sync.pushNow(file);
            return url;
        }, [this](const QString &url) {
            emit published(url);
            emit toast(tr("Published to Gists, link copied"), false);
        });
    });
}

QString Store::fixCommands() const {
    const QString repo = m_syncState.value("conflicted").toString();
    QStringList files;
    for (const QString &file : m_syncState.value("files").toStringList()) files << "'" + QString(file).replace("'", "'\\''") + "'";
    return "cd '" + QString(repo).replace("'", "'\\''") + "'\ngit status\n" + (files.isEmpty() ? QString() : "git add " + files.join(' ') + "\n") + "git rebase --continue\n";
}

void Store::saveGuardKey(const QString &key) {
    Keyring *keyring = m_keyring;
    inBackground([=] {
        if (key.trimmed().isEmpty()) return keyring->remove("typesafe") ? QString() : tr("The key couldn't be removed");
        QString why;
        return keyring->write("typesafe", "EdgeMark TypeSafe key", key.trimmed(), &why) ? QString() : why;
    }, [this, key](const QString &error) {
        error.isEmpty() ? emit toast(key.trimmed().isEmpty() ? tr("Key removed") : tr("Key saved in the keyring"), false) : complain(error);
    });
}

void Store::touchKey() {
    if (m_identity) m_idleTimer.start(m_settings->value("idleMinutes").toInt() * 60000);
}

void Store::withKey(const std::function<void()> &then) {
    if (m_identity) {
        touchKey();
        return then();
    }
    const int started = m_lockCount;
    Keyring *keyring = m_keyring;
    using Read = std::pair<std::optional<QString>, QString>;
    const bool pass = m_settings->value("keyStore").toString() == "protonPass";
    const QString vault = m_settings->value("passVault").toString(), item = m_settings->value("passItem").toString();
    inBackground([=] {
        QString why;
        auto secret = pass ? ProtonPass::read(vault, item, &why) : keyring->read("age-identity", &why);
        return Read(secret, why);
    }, [this, started, then](const Read &read) {
        if (m_identity) return then();
        if (started != m_lockCount) return;
        if (!read.first) return complain(read.second.isEmpty() ? tr("The encryption key isn't in the keyring. Run setup again and paste your recovery key.") : read.second);
        const auto identity = Age::Identity::parse(*read.first);
        if (!identity) return complain(tr("The stored key is not an age identity"));
        if (identity->recipient().text() != m_settings->value("recipient").toString())
            return complain(tr("The stored key is not the one these notes are encrypted to"));
        m_identity = identity;
        touchKey();
        for (Note &note : m_notes)
            if (note.encrypted && note.locked) note = m_vault->unlock(note);
        for (Note &note : m_trashed)
            if (note.encrypted && note.locked) note = m_vault->unlock(note);
        emit keyChanged();
        refresh();
        if (const Note *open = find(m_open); open && open->encrypted) emit editorReload(open->content);
        then();
    });
}

void Store::unlock() {
    withKey([] {});
}

void Store::lock() {
    ++m_lockCount;
    if (!m_identity) return;
    emit flushEditor();
    save();
    const Note *open = find(m_open);
    const bool openWasSecret = open && open->encrypted;
    auto drop = [this](Note &note) {
        if (!note.encrypted || m_dirty.contains(note.id)) return;
        note.content.clear();
        note.tags.clear();
        note.locked = true;
    };
    for (Note &note : m_notes) drop(note);
    for (Note &note : m_trashed) drop(note);
    for (TrashedFolder &folder : m_trashedFolders)
        for (Note &note : folder.notes) drop(note);
    m_identity.reset();
    m_idleTimer.stop();
    m_versions.setRows({});
    m_history.clear();
    emit keyChanged();
    if (openWasSecret) {
        m_open.clear();
        emit noteChanged();
        go(m_folder.isEmpty() ? "home" : "folder", "backward");
    } else {
        refresh();
    }
}

bool Store::replacesKey(const QString &key) const {
    const auto identity = Age::Identity::parse(key);
    const QString current = m_settings->value("recipient").toString();
    return identity && !current.isEmpty() && identity->recipient().text() != current;
}

bool Store::passAvailable() const {
    return ProtonPass::available();
}

void Store::findPassKey(const QString &vault, const QString &item) {
    using Read = std::pair<QString, QString>;
    inBackground([=] {
        QString why;
        const auto key = ProtonPass::read(vault.trimmed(), item.trimmed(), &why);
        return Read(key.value_or(QString()), why);
    }, [this](const Read &read) { emit passKeyFound(read.first, read.second); });
}

void Store::useKey(const QString &key, const QString &place, const QString &vault, const QString &item) {
    const auto identity = Age::Identity::parse(key);
    if (!identity) return emit keySaved(tr("This is not an age key. It starts with AGE-SECRET-KEY-1."));
    lock();
    Keyring *keyring = m_keyring;
    const bool pass = place == "protonPass";
    inBackground([=, text = identity->text()] {
        QString why;
        if (pass) return ProtonPass::write(vault.trimmed(), item.trimmed(), text, &why) ? QString() : why;
        if (!keyring->write("age-identity", "EdgeMark encryption key", text, &why)) return why.isEmpty() ? tr("The keyring refused the key") : why;
        return keyring->read("age-identity", &why) == text ? QString() : tr("The key didn't read back from the keyring");
    }, [=, this](const QString &error) {
        if (!error.isEmpty()) return emit keySaved(error);
        m_settings->set("keyStore", pass ? "protonPass" : "keyring");
        if (pass) {
            m_settings->set("passVault", vault.trimmed());
            m_settings->set("passItem", item.trimmed());
        }
        m_settings->set("recipient", identity->recipient().text());
        emit keyChanged();
        withKey([this] { emit keySaved({}); });
    });
}

void Store::encrypt(const QString &id) {
    if (!encryptionReady()) return emit encryptionNeeded(id);
    withKey([this, id] {
        emit flushEditor();
        save();
        Note *note = find(id);
        if (!note || note->encrypted || m_dirty.contains(id)) return;
        const QString before = note->content;
        if (!m_vault->seal(*note)) complain(m_vault->error());
        if (id == m_open && note->content != before) emit editorReload(note->content);
        settle();
        refresh();
    });
}

void Store::decryptForever(const QString &id) {
    withKey([this, id] {
        emit flushEditor();
        save();
        Note *note = find(id);
        if (!note || !note->encrypted || m_dirty.contains(id)) return;
        if (note->locked) return complain(note->lockError);
        const QString before = note->content;
        if (!m_vault->unseal(*note)) complain(m_vault->error());
        if (id == m_open && note->content != before) emit editorReload(note->content);
        settle();
        refresh();
    });
}

QVariantList Store::reminderOptions() const {
    const QHash<QString, QString> names{{"in1h", tr("In 1 hour")}, {"in3h", tr("In 3 hours")}, {"tonight", tr("Tonight")},
                                        {"tomorrowMorning", tr("Tomorrow morning")}, {"everyWeekday", tr("Every weekday")}};
    QVariantList options;
    for (const QString &option : Reminders::available(QDateTime::currentDateTime()))
    {
        const int hour = option == "tonight" ? 20 : option == "tomorrowMorning" || option == "everyWeekday" ? 9 : 0;
        options << QVariantMap{{"id", option}, {"name", names.value(option) + (hour ? " (" + QLocale().toString(QTime(hour, 0), QLocale::ShortFormat) + ")" : QString())}};
    }
    return options;
}

bool Store::hasReminder(const QString &id) const {
    return m_settings->value("reminders").toMap().contains(id);
}

void Store::storeReminders(const QVariantMap &reminders) {
    m_settings->set("reminders", reminders);
    scheduleReminders();
    refresh();
}

void Store::remind(const QString &id, const QString &option) {
    const auto trigger = Reminders::trigger(option, QDateTime::currentDateTime());
    if (!trigger.at.isValid()) return;
    QVariantMap all = m_settings->value("reminders").toMap();
    all[id] = QVariantMap{{"at", trigger.at.toUTC().toString(Qt::ISODate)}, {"weekdays", trigger.weekdays}};
    storeReminders(all);
}

void Store::suggestReminder(const QString &id) {
    const Note *note = find(id);
    if (!note || note->encrypted) return;
    const QDateTime now = QDateTime::currentDateTime();
    m_pool.start([this, id, keyring = m_keyring, now, title = note->title, content = note->content] {
        const QString key = keyring->read("typesafe").value_or(QString());
        const auto answer = SecretGuard::ask(key, Reminders::suggestionBody(title, content, now));
        const QString option = answer ? Reminders::parseSuggestion(*answer, Reminders::available(now)) : QString();
        if (!option.isEmpty()) QMetaObject::invokeMethod(this, [this, id, option] { emit reminderSuggested(id, option); });
    });
}

void Store::remindAt(const QString &id, const QDateTime &at) {
    if (at <= QDateTime::currentDateTime()) return complain(tr("Pick a time in the future"));
    QVariantMap all = m_settings->value("reminders").toMap();
    all[id] = QVariantMap{{"at", at.toUTC().toString(Qt::ISODate)}, {"weekdays", false}};
    storeReminders(all);
}

void Store::cancelReminder(const QString &id) {
    QVariantMap all = m_settings->value("reminders").toMap();
    if (all.remove(id)) storeReminders(all);
}

void Store::scheduleReminders() {
    QDateTime next;
    const QVariantMap all = m_settings->value("reminders").toMap();
    for (const QVariant &value : all) {
        const QDateTime at = QDateTime::fromString(value.toMap().value("at").toString(), Qt::ISODate);
        if (!next.isValid() || at < next) next = at;
    }
    if (!next.isValid()) return m_reminderTimer.stop();
    const qint64 wait = std::clamp<qint64>(QDateTime::currentDateTime().msecsTo(next), 0, 3600000);
    m_reminderTimer.start(int(wait));
}

void Store::checkReminders(const QDateTime &now) {
    QVariantMap all = m_settings->value("reminders").toMap();
    const QStringList ids = all.keys();
    bool changed = false;
    for (const QString &id : ids) {
        QVariantMap reminder = all[id].toMap();
        if (QDateTime::fromString(reminder["at"].toString(), Qt::ISODate) > now) continue;
        changed = true;
        if (reminder["weekdays"].toBool()) {
            reminder["at"] = Reminders::nextWeekday(now).toUTC().toString(Qt::ISODate);
            all[id] = reminder;
        } else {
            all.remove(id);
        }
        const Note *note = find(id);
        if (!note) continue;
        QString body;
        if (!note->encrypted)
            for (const QString &line : note->content.split('\n'))
                if (body.isEmpty() && !line.trimmed().isEmpty() && !line.trimmed().startsWith('#')) body = plainText(line);
        emit reminderDue(id, note->title, body);
    }
    changed ? storeReminders(all) : scheduleReminders();
}

void Store::shareSelection(const QString &text, int start, int end) {
    const Note *note = find(m_open);
    if (m_bridge && note && !note->encrypted) m_bridge->selection(text, start, end, m_vault->root() + "/" + note->diskPath());
}

void Store::sendToClaude(const QString &text, int start, int end) {
    const Note *note = find(m_open);
    if (!m_bridge || !note || note->encrypted) return;
    m_bridge->start(m_vault->root(), true);
    m_bridge->mention(text, start, end, m_vault->root() + "/" + note->diskPath());
}
