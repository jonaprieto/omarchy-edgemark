// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#pragma once

#include <QMap>
#include <QString>
#include <QStringList>

namespace Shell {

struct Result {
    int status = -1;
    QByteArray out, err;

    bool ok() const { return status == 0; }
    QString text() const { return QString::fromUtf8(out).trimmed(); }
    QString errorLine() const;
};

Result run(const QString &tool, const QStringList &arguments, const QString &directory = {}, int timeoutMs = 60000,
           const QMap<QString, QString> &environment = {}, const QByteArray &input = {});

} // namespace Shell
