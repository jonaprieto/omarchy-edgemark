// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#include "gists.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include "shell.h"

namespace Gists {
namespace {

QString trimmedOf(QString text, const QString &edges) {
    while (!text.isEmpty() && edges.contains(text.front())) text.remove(0, 1);
    while (!text.isEmpty() && edges.contains(text.back())) text.chop(1);
    return text;
}

Shell::Result gh(const QString &account, const QStringList &arguments, int timeoutMs) {
    const QString secret = token(account);
    if (secret.isEmpty()) return {1, {}, ("gh has no token for " + account).toUtf8()};
    return Shell::run("gh", arguments, {}, timeoutMs, {{"GH_TOKEN", secret}});
}

} // namespace

QStringList accountsIn(const QString &authStatus) {
    static const QRegularExpression colors("\\x1b\\[[0-9;]*[A-Za-z]"), login("Logged in to github\\.com account (\\S+)");
    QStringList found;
    for (auto it = login.globalMatch(QString(authStatus).remove(colors)); it.hasNext();)
        if (const QString name = it.next().captured(1); isLogin(name)) found << name;
    return found;
}

bool isLogin(const QString &login) {
    static const QRegularExpression pattern("^[A-Za-z0-9][A-Za-z0-9-]{0,38}\\z");
    return pattern.match(login).hasMatch();
}

bool isId(const QString &id) {
    static const QRegularExpression pattern("^[0-9a-f]{1,64}\\z");
    return pattern.match(id).hasMatch();
}

QString directoryName(const QString &description, const QString &id) {
    static const QRegularExpression unsafe("[^A-Za-z0-9._-]+"), hyphens("-{2,}");
    QString name = description.trimmed();
    name = trimmedOf(name.replace(unsafe, "-").replace(hyphens, "-"), "-.");
    name = trimmedOf(name.left(92), "-.");
    return !name.isEmpty() ? name : isId(id) ? id : QStringLiteral("gist");
}

QString idFromOrigin(const QString &url) {
    static const QRegularExpression pattern("^(?:https://(?:[^@/\\s]+@)?gist\\.github\\.com/|git@gist\\.github\\.com:)([0-9a-f]{1,64})(?:\\.git)?\\z");
    return pattern.match(url).captured(1);
}

QString loginFromOrigin(const QString &url) {
    static const QRegularExpression pattern("^https://([^@/\\s]+)@gist\\.github\\.com/");
    return idFromOrigin(url).isEmpty() ? QString() : pattern.match(url).captured(1);
}

QString idFromOutput(const QString &output) {
    static const QRegularExpression pattern("gist\\.github\\.com/(?:[^/\\s]+/)?([0-9a-f]+)");
    return pattern.match(output).captured(1);
}

QList<Gist> parse(const QByteArray &lines) {
    QList<Gist> gists;
    for (const QByteArray &line : lines.split('\n')) {
        const QJsonObject object = QJsonDocument::fromJson(line).object();
        Gist gist{object.value("id").toString(), object.value("description").toString(), {}, object.value("public").toBool()};
        for (const QJsonValue &file : object.value("files").toArray()) gist.files << file.toString();
        if (isId(gist.id)) gists << gist;
    }
    return gists;
}

QString webUrl(const QString &account, const QString &id, const QString &file) {
    static const QRegularExpression unsafe("[^a-z0-9]+");
    QString url = "https://gist.github.com/" + (account.isEmpty() ? QString() : account + "/") + id;
    if (!file.isEmpty()) url += "#file-" + trimmedOf(file.toLower().replace(unsafe, "-"), "-");
    return url;
}

QString cloneUrl(const QString &account, const QString &id) {
    return "https://" + account + "@gist.github.com/" + id + ".git";
}

QStringList accounts() {
    const auto status = Shell::run("gh", {"auth", "status"});
    return accountsIn(QString::fromUtf8(status.out + "\n" + status.err));
}

QString token(const QString &account) {
    const auto result = Shell::run("gh", {"auth", "token", "--user", account});
    return result.ok() ? result.text() : QString();
}

Service github() {
    Service service;
    service.list = [](const QString &account) -> Outcome<QList<Gist>> {
        const auto result = gh(account, {"api", "--paginate", "/gists?per_page=100", "--jq", ".[] | {id, description, public, files: (.files | keys)}"}, 120000);
        if (!result.ok()) return {{}, result.errorLine()};
        return {parse(result.out), {}};
    };
    service.create = [](const QString &account, const QString &file, const QString &description, bool isPublic) -> Outcome<QString> {
        QStringList arguments{"gist", "create", "--desc", description};
        if (isPublic) arguments << "--public";
        const auto result = gh(account, arguments << "--" << file, 120000);
        const QString id = idFromOutput(QString::fromUtf8(result.out + "\n" + result.err));
        if (!result.ok() || id.isEmpty()) return {{}, result.ok() ? "could not read gist id from gh output" : result.errorLine()};
        return {id, {}};
    };
    service.remove = [](const QString &account, const QString &id) -> QString {
        if (!isId(id)) return "invalid gist id";
        const auto result = gh(account, {"gist", "delete", id, "--yes"}, 60000);
        return result.ok() ? QString() : result.errorLine();
    };
    service.cloneUrl = cloneUrl;
    service.discard = [](const QString &directory) { return QFile::moveToTrash(directory); };
    return service;
}

} // namespace Gists
