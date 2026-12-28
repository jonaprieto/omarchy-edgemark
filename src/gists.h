// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#pragma once

#include <QStringList>
#include <functional>
#include <optional>

namespace Gists {

struct Gist {
    QString id, description;
    QStringList files;
    bool isPublic = false;
};
template <typename T> struct Outcome {
    std::optional<T> value;
    QString error;
};

QStringList accountsIn(const QString &authStatus);
bool isLogin(const QString &login);
bool isId(const QString &id);
QString directoryName(const QString &description, const QString &id);
QString idFromOrigin(const QString &url);
QString loginFromOrigin(const QString &url);
QString idFromOutput(const QString &output);
QList<Gist> parse(const QByteArray &lines);
QString webUrl(const QString &account, const QString &id, const QString &file = {});
QString cloneUrl(const QString &account, const QString &id);

QStringList accounts();
QString token(const QString &account);

struct Service {
    std::function<Outcome<QList<Gist>>(const QString &account)> list;
    std::function<Outcome<QString>(const QString &account, const QString &file, const QString &description, bool isPublic)> create;
    std::function<QString(const QString &account, const QString &id)> remove;
    std::function<QString(const QString &account, const QString &id)> cloneUrl;
    std::function<bool(const QString &directory)> discard;
};
Service github();

} // namespace Gists
