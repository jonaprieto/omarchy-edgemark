// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#include "gitrepo.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QSaveFile>

namespace {

QString readFirstLine(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readLine()).trimmed() : QString();
}

QStringList splitNul(const QByteArray &out) {
    return QString::fromUtf8(out).split(QChar(0), Qt::SkipEmptyParts);
}

QMutex accountLock;
QString fallbackAccount;

} // namespace

void GitRepo::setFallbackAccount(const QString &account) {
    QMutexLocker lock(&accountLock);
    fallbackAccount = account;
}

QStringList GitRepo::identity() const {
    QMutexLocker lock(&accountLock);
    if (fallbackAccount.isEmpty() || !git({"config", "user.email"}).text().isEmpty()) return {};
    return {"-c", "user.name=" + fallbackAccount, "-c", "user.email=" + fallbackAccount + "@users.noreply.github.com"};
}

QStringList GitRepo::credentials() {
    static const QString helper = "!f() { test \"$1\" = get || return 0; while IFS== read -r key value; do test \"$key\" = username && user=$value; done; "
                                  "token=$(gh auth token --hostname github.com --user \"$user\") && echo \"username=${user:-x-access-token}\" && echo \"password=$token\"; }; f";
    return {"-c", "credential.https://github.com.helper=" + helper, "-c", "credential.https://gist.github.com.helper=" + helper};
}

QStringList GitRepo::indexMerger() {
    const QString program = QCoreApplication::applicationDirPath() + "/edgemark";
    return {"-c", "merge.edgemark.driver='" + QString(program).replace("'", "'\\''") + "' merge-index %O %A %B"};
}

QString GitRepo::resolve(const QString &path) {
    QString head = QDir::cleanPath(QFileInfo(path).absoluteFilePath()), tail;
    while (head != "/" && !QFileInfo::exists(head)) {
        tail.prepend("/" + QFileInfo(head).fileName());
        head = QFileInfo(head).path();
    }
    return QDir::cleanPath(QFileInfo(head).canonicalFilePath() + tail);
}

GitRepo::GitRepo(const QString &path) : m_path(resolve(path)) {}

QString GitRepo::gitDirectory() const {
    const QString dot = m_path + "/.git";
    if (QFileInfo(dot).isDir()) return dot;
    const QString line = readFirstLine(dot);
    return line.startsWith("gitdir:") ? QDir::cleanPath(QDir(m_path).absoluteFilePath(line.mid(7).trimmed())) : QString();
}

QString GitRepo::commonDirectory() const {
    const QString own = gitDirectory();
    if (own.isEmpty()) return {};
    const QString common = readFirstLine(own + "/commondir");
    return common.isEmpty() ? own : QDir::cleanPath(QDir(own).absoluteFilePath(common));
}

bool GitRepo::isRepo() const {
    const QString directory = gitDirectory();
    return !directory.isEmpty() && QFileInfo(directory).isDir();
}

bool GitRepo::hasOrigin() const {
    QFile config(commonDirectory() + "/config");
    return isRepo() && config.open(QIODevice::ReadOnly) && config.readAll().contains("[remote \"origin\"]");
}

bool GitRepo::rebasing() const {
    const QString directory = gitDirectory();
    return !directory.isEmpty() && (QFileInfo::exists(directory + "/rebase-merge") || QFileInfo::exists(directory + "/rebase-apply"));
}

Shell::Result GitRepo::git(const QStringList &arguments, int timeoutMs) const {
    return Shell::run("git", credentials() + indexMerger() + arguments, m_path, timeoutMs);
}

QString GitRepo::origin() const {
    return git({"config", "--get", "remote.origin.url"}).text();
}

QString GitRepo::head() const {
    const auto result = git({"rev-parse", "--verify", "-q", "HEAD"});
    return result.ok() ? result.text() : QString();
}

QString GitRepo::branch() const {
    return git({"symbolic-ref", "--short", "-q", "HEAD"}).text();
}

QStringList GitRepo::conflicts() const {
    return splitNul(git({"diff", "--name-only", "--diff-filter=U", "-z"}).out);
}

bool GitRepo::stage() const {
    git({"add", "-A"});
    return dirty();
}

bool GitRepo::dirty() const {
    return !git({"status", "--porcelain"}).text().isEmpty();
}

bool GitRepo::hasUpstream() const {
    return git({"rev-parse", "--abbrev-ref", "@{u}"}).ok();
}

bool GitRepo::unpushed() const {
    if (head().isEmpty()) return false;
    const auto result = git({"rev-list", "--count", "@{u}..HEAD"});
    return !result.ok() || result.text().toInt() > 0;
}

Shell::Result GitRepo::commit(const QString &message) const {
    return git(identity() + QStringList{"commit", "-q", "-m", message});
}

Shell::Result GitRepo::pull(bool autostash, int timeoutMs) const {
    return git(identity() + QStringList{"pull", "--rebase", autostash ? "--autostash" : "--no-autostash"}, timeoutMs);
}

Shell::Result GitRepo::push(int timeoutMs) const {
    const auto result = git({"push", "-q"}, timeoutMs);
    if (!result.ok() && result.err.contains("no upstream branch")) return git({"push", "-q", "-u", "origin", "HEAD"}, timeoutMs);
    return result;
}

bool GitRepo::stampCommitDates() const {
    const auto status = git({"status", "--porcelain"});
    if (!status.ok() || !status.out.isEmpty()) return false;
    bool changed = false;
    for (const QString &name : splitNul(git({"ls-files", "-z"}).out)) {
        bool valid = false;
        const qint64 seconds = git({"--literal-pathspecs", "log", "-1", "--format=%ct", "--", name}).text().toLongLong(&valid);
        QFile file(m_path + "/" + name);
        if (!valid || QFileInfo(file).lastModified().toSecsSinceEpoch() <= seconds) continue;
        if (file.open(QIODevice::ReadWrite | QIODevice::ExistingOnly)
            && file.setFileTime(QDateTime::fromSecsSinceEpoch(seconds), QFileDevice::FileModificationTime))
            changed = true;
    }
    return changed;
}

bool GitRepo::appendMissing(const QStringList &lines, const QString &path) {
    QFile current(path);
    QString text = current.open(QIODevice::ReadOnly) ? QString::fromUtf8(current.readAll()) : QString();
    current.close();
    QStringList present, missing;
    for (const QString &line : text.split('\n')) present << line.trimmed();
    for (const QString &line : lines)
        if (!present.contains(line)) missing << line;
    if (missing.isEmpty()) return false;
    if (!text.isEmpty() && !text.endsWith('\n')) text += '\n';
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write((text + missing.join('\n') + "\n").toUtf8()) > 0 && file.commit();
}

void GitRepo::excludeLocally(const QStringList &patterns) const {
    if (isRepo()) appendMissing(patterns, commonDirectory() + "/info/exclude");
}

void GitRepo::setAttributes() const {
    if (isRepo()) appendMissing({"*.age binary", ".edgemark/meta.json merge=edgemark"}, commonDirectory() + "/info/attributes");
}

QList<GitRepo::Version> GitRepo::history(const QString &file, int limit) const {
    const auto log = git({"--literal-pathspecs", "log", "--follow", "--name-only", "-z", "-n", QString::number(limit),
                          "--format=%x01%H%x02%ct%x02%s", "--", file});
    QList<Version> versions;
    for (const QString &entry : QString::fromUtf8(log.out).split(QChar(1), Qt::SkipEmptyParts)) {
        const QStringList fields = entry.section(QChar(0), 0, 0).split(QChar(2));
        QString path = entry.section(QChar(0), 1);
        path.remove(QChar(0));
        while (path.startsWith('\n')) path.remove(0, 1);
        if (fields.size() < 3 || path.isEmpty()) continue;
        versions << Version{fields[0], path, fields[2], QDateTime::fromSecsSinceEpoch(fields[1].toLongLong())};
    }
    return versions;
}

std::optional<QByteArray> GitRepo::contentAt(const Version &version) const {
    const auto result = git({"cat-file", "blob", version.commit + ":" + version.path});
    return result.ok() ? std::optional(result.out) : std::nullopt;
}
