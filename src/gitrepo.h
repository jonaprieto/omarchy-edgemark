// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#pragma once

#include <QDateTime>
#include <QList>
#include <optional>

#include "shell.h"

class GitRepo {
public:
    struct Version {
        QString commit, path, subject;
        QDateTime date;
    };

    explicit GitRepo(const QString &path);

    QString path() const { return m_path; }
    bool isRepo() const;
    bool hasOrigin() const;
    bool rebasing() const;

    Shell::Result git(const QStringList &arguments, int timeoutMs = 60000) const;
    QString origin() const;
    QString head() const;
    QString branch() const;
    QStringList conflicts() const;
    bool stage() const;
    bool dirty() const;
    bool hasUpstream() const;
    bool unpushed() const;
    static void setFallbackAccount(const QString &account);
    QStringList identity() const;
    static QStringList credentials();
    static QStringList indexMerger();
    Shell::Result commit(const QString &message) const;
    Shell::Result pull(bool autostash, int timeoutMs) const;
    Shell::Result push(int timeoutMs) const;
    bool stampCommitDates() const;
    void excludeLocally(const QStringList &patterns) const;
    void setAttributes() const;

    QList<Version> history(const QString &file, int limit = 200) const;
    std::optional<QByteArray> contentAt(const Version &version) const;

    static bool appendMissing(const QStringList &lines, const QString &file);
    static QString resolve(const QString &path);

private:
    QString gitDirectory() const;
    QString commonDirectory() const;

    QString m_path;
};
