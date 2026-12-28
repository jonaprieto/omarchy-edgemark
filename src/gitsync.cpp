// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#include "gitsync.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSysInfo>
#include <algorithm>
#include <future>

#include "filerules.h"
#include "notetext.h"

namespace {

const QStringList rootExcludes{".trash/", ".DS_Store", "Gists/"};
const QStringList gistExcludes{"*/", ".DS_Store"};

} // namespace

QString SyncOptions::commitMessage(const QDateTime &now) const {
    QString message = commitTemplate.trimmed().isEmpty() ? QStringLiteral("notes: {date}") : commitTemplate;
    return message.replace("{date}", now.toString("yyyy-MM-dd HH:mm")).replace("{host}", QSysInfo::machineHostName());
}

SyncState SyncState::aggregate(const QList<SyncState> &states) {
    SyncState result;
    for (const SyncState &state : states) {
        if (state.kind == Held && result.kind == Held) result.files << state.files;
        else if (state.kind > result.kind) result = state;
        else if (state.kind == Idle && result.kind == Idle && state.lastSync > result.lastSync) result.lastSync = state.lastSync;
    }
    return result;
}

GitSync::GitSync(QObject *parent) : QObject(parent) {}

SyncOptions GitSync::options() const {
    QMutexLocker lock(&m_mutex);
    return m_options;
}

QString GitSync::guardStatus() const {
    QMutexLocker lock(&m_mutex);
    return m_guardStatus;
}

GitSync::EntryPtr GitSync::entry(const QString &repo) const {
    QMutexLocker lock(&m_mutex);
    EntryPtr &found = m_entries[repo];
    if (!found) found = std::make_shared<Entry>();
    return found;
}

void GitSync::setState(const EntryPtr &entry, const SyncState &state) {
    {
        QMutexLocker lock(&m_mutex);
        entry->state = state;
    }
    emit stateChanged();
}

SyncState GitSync::settled(const EntryPtr &entry) const {
    QMutexLocker lock(&m_mutex);
    if (entry->held.isEmpty()) return {SyncState::Idle, {}, {}, entry->lastSync};
    QStringList files;
    for (const auto &verdict : entry->held) files << verdict.path;
    return {SyncState::Held, files, {}, entry->lastSync};
}

bool GitSync::active() const {
    QMutexLocker lock(&m_mutex);
    if (!m_options.enabled || m_root.isEmpty()) return false;
    const GitRepo repo(m_root);
    return repo.isRepo() && repo.hasOrigin();
}

QStringList GitSync::gistRepos() const {
    QStringList found;
    const QDir directory(m_root + "/Gists");
    for (const QString &name : directory.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))
        if (const GitRepo repo(directory.filePath(name)); repo.isRepo()) found << repo.path();
    return found;
}

QStringList GitSync::repos() const {
    if (!active()) return {};
    QMutexLocker lock(&m_mutex);
    QStringList found{m_root};
    for (const QString &path : gistRepos())
        if (!m_detached.contains(path) && GitRepo(path).hasOrigin()) found << path;
    return found;
}

QString GitSync::repoContaining(const QString &path) const {
    const QString resolved = GitRepo::resolve(path);
    QString best;
    for (const QString &repo : repos())
        if (resolved.startsWith(repo + "/") && repo.size() > best.size()) best = repo;
    return best;
}

SyncState GitSync::state() const {
    QList<SyncState> states;
    for (const QString &repo : repos()) states << stateOf(repo);
    return SyncState::aggregate(states);
}

SyncState GitSync::stateOf(const QString &path) const {
    const EntryPtr found = entry(path);
    QMutexLocker lock(&m_mutex);
    return found->state;
}

QHash<QString, QList<SecretGuard::Verdict>> GitSync::held() const {
    QMutexLocker lock(&m_mutex);
    QHash<QString, QList<SecretGuard::Verdict>> result;
    for (auto it = m_entries.cbegin(); it != m_entries.cend(); ++it)
        if (!it.value()->held.isEmpty()) result.insert(it.key(), it.value()->held);
    return result;
}

void GitSync::setOptions(const SyncOptions &options) {
    {
        QMutexLocker lock(&m_mutex);
        m_options = options;
    }
    GitRepo::setFallbackAccount(options.account);
    emit stateChanged();
}

void GitSync::configure(const QString &root, const SyncOptions &options) {
    {
        QMutexLocker lock(&m_mutex);
        m_entries.clear();
        m_detached.clear();
        m_lastPull = m_lastDiscovery = {};
        GitRepo::setFallbackAccount(options.account);
        m_root = root.isEmpty() ? QString() : GitRepo::resolve(root);
        m_options = options;
    }
    if (const GitRepo repo(m_root); !m_root.isEmpty() && repo.isRepo()) {
        repo.excludeLocally(rootExcludes);
        repo.setAttributes();
    }
    for (const QString &path : gistRepos()) {
        GitRepo(path).excludeLocally(gistExcludes);
        GitRepo(path).setAttributes();
    }
    refresh();
    emit stateChanged();
}

void GitSync::refresh() {
    for (const QString &path : repos()) {
        const GitRepo repo(path);
        const EntryPtr own = entry(path);
        if (paused(repo, own)) continue;
        const auto kind = stateOf(path).kind;
        if (kind == SyncState::Error || kind == SyncState::Held) continue;
        if (repo.dirty() || repo.unpushed()) setState(own, {SyncState::Pending, {}, {}, own->lastSync});
    }
}

bool GitSync::paused(const GitRepo &repo, const EntryPtr &entry) {
    const QStringList files = repo.conflicts();
    if (files.isEmpty() && !repo.rebasing()) return false;
    setState(entry, {SyncState::Conflict, files, {}, entry->lastSync});
    return true;
}

void GitSync::failed(const GitRepo &repo, const EntryPtr &entry, const Shell::Result &result) {
    const QStringList files = repo.conflicts();
    if (!files.isEmpty()) setState(entry, {SyncState::Conflict, files, {}, entry->lastSync});
    else setState(entry, {SyncState::Error, {}, result.errorLine(), entry->lastSync});
}

void GitSync::noteActivity(const QString &path) {
    if (!active()) return;
    const QString containing = path.isEmpty() ? QString() : repoContaining(path);
    for (const QString &repo : containing.isEmpty() ? repos() : QStringList{containing}) {
        const EntryPtr own = entry(repo);
        if (const auto kind = stateOf(repo).kind; kind != SyncState::Conflict && kind != SyncState::Error)
            setState(own, {SyncState::Pending, {}, {}, own->lastSync});
        const bool gist = repo != m_root;
        if (gist && !m_options.gistAutoPush) continue;
        if (!own->timer) {
            own->timer = std::make_unique<QTimer>();
            own->timer->setSingleShot(true);
            connect(own->timer.get(), &QTimer::timeout, this, [this, repo] { commitAndPush(repo); });
        }
        own->timer->start((gist ? m_options.gistDebounceSeconds : m_options.debounceSeconds) * unitMs);
    }
}

std::optional<bool> GitSync::guardStaged(const GitRepo &repo, const EntryPtr &own) {
    if (!m_options.guard) {
        QMutexLocker lock(&m_mutex);
        own->held.clear();
        m_guardStatus = tr("The secrets guard is off");
        return true;
    }
    QList<SecretGuard::Verdict> held;
    QList<SecretGuard::Item> items;
    auto stop = [&](const Shell::Result &result) {
        failed(repo, own, result);
        return std::nullopt;
    };
    const auto names = repo.git({"diff", "--cached", "--name-only", "--diff-filter=d", "-z"});
    if (!names.ok()) return stop(names);
    for (const QString &path : QString::fromUtf8(names.out).split(QChar(0), Qt::SkipEmptyParts)) {
        if (SecretGuard::isEncrypted(path)) continue;
        const auto diff = repo.git({"--literal-pathspecs", "diff", "--cached", "-U0", "--no-color", "--no-ext-diff", "--", path});
        if (!diff.ok()) return stop(diff);
        QString text = SecretGuard::addedLines(QString::fromUtf8(diff.out));
        if (diff.out.contains("\nBinary files ")) {
            const auto staged = repo.git({"cat-file", "blob", ":" + path});
            if (!staged.ok()) return stop(staged);
            if (NoteText::isWide(staged.out) || FileRules::extension(path).toLower() == "md") text = NoteText::decode(staged.out);
        }
        const QString hash = SecretGuard::contentHash(path, text);
        const auto known = std::find_if(own->held.cbegin(), own->held.cend(), [&](const auto &v) { return v.path == path && v.hash == hash; });
        if (known != own->held.cend() && !m_options.allowedHashes.contains(hash)) held << *known;
        else items << SecretGuard::Item{path, text};
    }
    if (!items.isEmpty()) {
        const auto review = SecretGuard::review(items, scorer ? scorer : [](const QString &) { return std::nullopt; }, false, m_options.allowedHashes);
        for (const auto &verdict : review.verdicts)
            if (verdict.held()) held << verdict;
        QMutexLocker lock(&m_mutex);
        m_guardStatus = review.scorerAvailable ? tr("Checked by rules and Jev") : tr("Checked by rules only");
    }
    for (const auto &verdict : held)
        if (const auto reset = repo.git({"--literal-pathspecs", "reset", "-q", "--", verdict.path}); !reset.ok()) return stop(reset);
    {
        QMutexLocker lock(&m_mutex);
        own->held = held;
    }
    return held.isEmpty() || !repo.git({"diff", "--cached", "--quiet"}).ok();
}

bool GitSync::pull(const QString &path) {
    const GitRepo repo(path);
    const EntryPtr own = entry(path);
    if (paused(repo, own) || !repo.hasUpstream()) return false;
    setState(own, {SyncState::Syncing, {}, {}, own->lastSync});
    const auto ready = repo.stage() ? guardStaged(repo, own) : false;
    if (!ready) return false;
    if (*ready) {
        if (const auto result = repo.commit(m_options.commitMessage()); !result.ok()) {
            failed(repo, own, result);
            return false;
        }
    }
    const QString before = repo.head();
    const auto result = repo.pull(!own->held.isEmpty(), 120000);
    if (!result.ok()) {
        failed(repo, own, result);
        return false;
    }
    bool changed = repo.head() != before;
    if (path != m_root && (changed || !own->dated)) {
        own->dated = true;
        changed = repo.stampCommitDates() || changed;
    }
    if (paused(repo, own)) return changed;
    own->lastSync = QDateTime::currentDateTime();
    setState(own, repo.unpushed() ? SyncState{SyncState::Pending, {}, {}, own->lastSync} : settled(own));
    return changed;
}

void GitSync::pullAll(bool force) {
    const QDateTime now = QDateTime::currentDateTime();
    const bool throttled = !force && m_lastPull.isValid() && m_lastPull.secsTo(now) < m_options.pullIntervalSeconds;
    bool changed = false;
    if (active() && !throttled) {
        if (force || !m_lastDiscovery.isValid() || m_lastDiscovery.secsTo(now) >= 3600) {
            m_lastDiscovery = now;
            m_found = discoverGists();
            changed = m_found > 0;
        }
        const QStringList all = repos();
        constexpr qsizetype width = 6;
        for (qsizetype from = 0; from < all.size(); from += width) {
            std::vector<std::future<bool>> running;
            for (const QString &repo : all.mid(from, width))
                running.push_back(std::async(std::launch::async, [this, repo] { return pull(repo); }));
            for (auto &future : running) changed = future.get() || changed;
        }
        m_lastPull = QDateTime::currentDateTime();
    }
    changed = changed || m_reloadOwed;
    m_reloadOwed = false;
    emit pullFinished(changed);
}

void GitSync::commitAndPush(const QString &path, int timeoutMs) {
    if (!active()) return;
    const GitRepo repo(path);
    const EntryPtr own = entry(repo.path());
    if (own->timer) own->timer->stop();
    if (paused(repo, own)) return;
    const auto ready = repo.stage() ? guardStaged(repo, own) : false;
    if (!ready) return;
    const bool staged = *ready;
    if (!staged && !repo.unpushed()) {
        setState(own, settled(own));
        return;
    }
    setState(own, {SyncState::Syncing, {}, {}, own->lastSync});
    if (staged) {
        if (const auto result = repo.commit(m_options.commitMessage()); !result.ok()) {
            failed(repo, own, result);
            return;
        }
    }
    auto pushed = repo.push(timeoutMs);
    if (!pushed.ok() && (pushed.err.contains("rejected") || pushed.err.contains("fetch first"))) {
        const QString before = repo.head();
        const auto pulled = repo.pull(!own->held.isEmpty(), timeoutMs);
        if (repo.head() != before || !repo.conflicts().isEmpty()) m_reloadOwed = true;
        if (!pulled.ok()) {
            failed(repo, own, pulled);
            return;
        }
        if (paused(repo, own)) return;
        pushed = repo.push(timeoutMs);
    }
    if (!pushed.ok()) {
        failed(repo, own, pushed);
        return;
    }
    own->lastSync = QDateTime::currentDateTime();
    setState(own, settled(own));
}

void GitSync::pushNow(const QString &path) {
    if (const QString repo = repoContaining(path); !repo.isEmpty()) commitAndPush(repo);
}

void GitSync::syncNow() {
    pullAll(true);
    for (const QString &repo : repos()) commitAndPush(repo);
    refresh();
    if (m_reloadOwed) {
        m_reloadOwed = false;
        emit pullFinished(true);
    }
}

int GitSync::updateGists() {
    m_found = 0;
    pullAll(true);
    return m_found;
}

QHash<QString, Gists::Gist> GitSync::knownGists() const {
    QMutexLocker lock(&m_mutex);
    return m_known;
}

void GitSync::flush(int timeoutMs) {
    if (!m_options.pushOnQuit) return;
    for (const QString &repo : repos()) commitAndPush(repo, timeoutMs);
}

void GitSync::allowHeld(const QString &repo, const QString &path) {
    const EntryPtr own = entry(repo);
    {
        QMutexLocker lock(&m_mutex);
        for (const auto &verdict : own->held)
            if (verdict.path == path) m_options.allowedHashes << verdict.hash;
        own->held.removeIf([&](const auto &verdict) { return verdict.path == path; });
    }
    emit optionsChanged(m_options);
    noteActivity(repo + "/" + path);
}

QList<SecretGuard::Verdict> GitSync::checkBeforePublish(const QString &path, bool strict) {
    QFile file(path);
    if (!m_options.guard || !file.open(QIODevice::ReadOnly)) return {};
    const QString name = QFileInfo(path).fileName(), text = NoteText::decode(file.readAll());
    if (SecretGuard::isEncrypted(name, text)) return {};
    auto review = SecretGuard::review({{name, text}}, scorer ? scorer : [](const QString &) { return std::nullopt; }, strict);
    review.verdicts.removeIf([](const auto &verdict) { return !verdict.held(); });
    return review.verdicts;
}

int GitSync::discoverGists() {
    if (!m_options.syncGists || m_options.account.isEmpty()) return 0;
    const auto listed = gists.list(m_options.account);
    if (!listed.value) return -1;
    QSet<QString> ids, known, detached;
    for (const auto &gist : *listed.value) ids << gist.id;
    for (const QString &path : gistRepos()) {
        const QString origin = GitRepo(path).origin(), id = Gists::idFromOrigin(origin), login = Gists::loginFromOrigin(origin);
        if (id.isEmpty()) continue;
        known << id;
        const bool ours = login.isEmpty() || login.compare(m_options.account, Qt::CaseInsensitive) == 0;
        if (ours && !ids.contains(id)) detached << path;
    }
    {
        QMutexLocker lock(&m_mutex);
        m_detached = detached;
        for (const auto &gist : *listed.value) m_known[gist.id] = gist;
    }
    int cloned = 0;
    for (const auto &gist : *listed.value)
        if (!known.contains(gist.id) && !m_options.hiddenGists.contains(gist.id) && !cloneGist(gist).isEmpty()) ++cloned;
    return cloned;
}

QString GitSync::cloneGist(const Gists::Gist &gist) {
    const QString parent = m_root + "/Gists", base = Gists::directoryName(gist.description, gist.id);
    QDir().mkpath(parent);
    QString name = base;
    if (QFileInfo::exists(parent + "/" + name)) name = base + "-" + gist.id.left(7);
    if (QFileInfo::exists(parent + "/" + name)) name = base + "-" + gist.id;
    const QString target = parent + "/" + name;
    const auto result = GitRepo(parent).git({"clone", "-q", "--", gists.cloneUrl(m_options.account, gist.id), target}, 120000);
    if (!result.ok()) {
        setState(entry(target), {SyncState::Error, {}, result.errorLine(), {}});
        return {};
    }
    const GitRepo repo(target);
    repo.excludeLocally(gistExcludes);
    repo.setAttributes();
    repo.stampCommitDates();
    return repo.path();
}

QString GitSync::gistUrl(const QString &file) const {
    const QString repo = repoContaining(file);
    if (repo.isEmpty() || repo == m_root) return {};
    const QString origin = GitRepo(repo).origin(), id = Gists::idFromOrigin(origin);
    if (id.isEmpty()) return {};
    const bool several = QDir(repo).entryList(QDir::Files).size() > 1;
    return Gists::webUrl(m_options.account, id, several ? QFileInfo(file).fileName() : QString());
}

QString GitSync::discardGist(const QString &directory) {
    if (!gists.discard(directory)) return tr("The gist's folder can't be moved to the trash");
    QMutexLocker lock(&m_mutex);
    m_entries.remove(directory);
    m_detached.remove(directory);
    emit stateChanged();
    return {};
}

QString GitSync::deleteGist(const QString &directory) {
    const GitRepo repo(directory);
    const QString origin = repo.origin(), id = Gists::idFromOrigin(origin), login = Gists::loginFromOrigin(origin);
    if (id.isEmpty() || repo.path() == m_root) return tr("This folder isn't a gist");
    if (const QString error = gists.remove(login.isEmpty() ? m_options.account : login, id); !error.isEmpty()) return error;
    return discardGist(repo.path());
}

QString GitSync::hideGist(const QString &directory) {
    const GitRepo repo(directory);
    const QString id = Gists::idFromOrigin(repo.origin());
    if (id.isEmpty() || repo.path() == m_root) return tr("This folder isn't a gist");
    if (const QString error = discardGist(repo.path()); !error.isEmpty()) return error;
    {
        QMutexLocker lock(&m_mutex);
        m_options.hiddenGists << id;
    }
    emit optionsChanged(m_options);
    return {};
}

QString GitSync::publishGist(const QString &file, const QString &description, bool isPublic, QString *directory) {
    if (m_options.account.isEmpty()) return tr("Choose a GitHub account first");
    const auto created = gists.create(m_options.account, file, description, isPublic);
    if (!created.value) return created.error;
    const QString clone = cloneGist({*created.value, description, {}});
    if (clone.isEmpty()) return tr("The gist was created but couldn't be copied here; it will appear after the next sync");
    QFile::remove(clone + "/" + QFileInfo(file).fileName());
    if (directory) *directory = clone;
    return {};
}

QString GitSync::ensureRepo(bool writeIgnore) {
    if (m_root.isEmpty()) return tr("There is no notes folder");
    const GitRepo repo(m_root);
    if (!repo.isRepo())
        if (const auto result = repo.git({"init", "-q", "-b", "main"}); !result.ok()) return result.errorLine();
    repo.excludeLocally(rootExcludes);
    repo.setAttributes();
    if (writeIgnore && !QFileInfo::exists(m_root + "/.gitignore")) GitRepo::appendMissing(rootExcludes, m_root + "/.gitignore");
    if (repo.rebasing()) return {};
    const auto ready = repo.stage() ? guardStaged(repo, entry(m_root)) : false;
    if (!ready) return stateOf(m_root).message;
    if (*ready)
        if (const auto result = repo.commit(repo.head().isEmpty() ? "notes: initial import" : m_options.commitMessage()); !result.ok()) return result.errorLine();
    return {};
}

QString GitSync::connectRemote(const QString &url, const QString &branch) {
    if (const QString error = ensureRepo(false); !error.isEmpty()) return error;
    const GitRepo repo(m_root);
    const QString oldBranch = repo.branch(), oldOrigin = repo.origin();
    auto rollBack = [&](const QString &error) {
        if (repo.rebasing()) repo.git({"rebase", "--abort"});
        if (oldOrigin.isEmpty()) repo.git({"remote", "remove", "origin"});
        else repo.git({"remote", "set-url", "origin", oldOrigin});
        if (!oldBranch.isEmpty()) repo.git({"branch", "-M", oldBranch});
        return error;
    };
    if (const auto set = repo.git({"remote", oldOrigin.isEmpty() ? "add" : "set-url", "origin", url}); !set.ok())
        return rollBack(set.errorLine());
    if (!branch.isEmpty()) {
        if (const auto renamed = repo.git({"branch", "-M", branch}); !renamed.ok()) return rollBack(renamed.errorLine());
        const bool stash = !entry(m_root)->held.isEmpty();
        const auto pulled = repo.git(repo.identity() + QStringList{"pull", "-q", "--rebase", stash ? "--autostash" : "--no-autostash",
                                      "--allow-unrelated-histories", "origin", branch}, 120000);
        if (!pulled.ok()) {
            const QStringList files = repo.conflicts();
            return rollBack(files.isEmpty() ? pulled.errorLine() : tr("Conflict: %1").arg(files.join(", ")));
        }
        repo.git({"branch", "--set-upstream-to=origin/" + branch, branch});
    }
    if (GitRepo::appendMissing(rootExcludes, m_root + "/.gitignore")) {
        repo.git({"add", ".gitignore"});
        if (const auto result = repo.commit("notes: ignore local folders"); !result.ok()) return rollBack(result.errorLine());
    }
    const auto held = entry(m_root)->held;
    configure(m_root, m_options);
    entry(m_root)->held = held;
    return {};
}

QString GitSync::connectExisting(const QString &ownerRepo) {
    if (m_options.account.isEmpty()) return tr("Choose a GitHub account first");
    const auto view = Shell::run("gh", {"repo", "view", ownerRepo, "--json", "defaultBranchRef", "--jq", ".defaultBranchRef.name"}, {}, 60000,
                                 {{"GH_TOKEN", Gists::token(m_options.account)}});
    if (!view.ok()) return view.errorLine();
    const QString branch = view.text() == "null" ? QString() : view.text();
    return connectRemote("https://" + m_options.account + "@github.com/" + ownerRepo + ".git", branch);
}

QString GitSync::createPrivateRepo(const QString &name) {
    if (m_options.account.isEmpty()) return tr("Choose a GitHub account first");
    if (const QString error = ensureRepo(true); !error.isEmpty()) return error;
    const auto created = Shell::run("gh", {"repo", "create", name, "--private", "--source", m_root, "--remote", "origin"}, m_root, 120000,
                                    {{"GH_TOKEN", Gists::token(m_options.account)}});
    if (!created.ok()) return created.errorLine();
    GitRepo(m_root).git({"remote", "set-url", "origin", "https://" + m_options.account + "@github.com/" + m_options.account + "/" + name + ".git"});
    configure(m_root, m_options);
    return {};
}
