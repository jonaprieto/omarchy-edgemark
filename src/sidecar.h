// The notes' ids, dates and tags in .edgemark/meta.json, shared with the Mac
// app through git. Ported from EdgeMark's SidecarStore.swift (GPL-3.0).
#pragma once

#include <QCoreApplication>
#include <QDateTime>
#include <QJsonObject>
#include <QMap>
#include <QStringList>

class Sidecar {
    Q_DECLARE_TR_FUNCTIONS(Sidecar)

public:
    struct Note {
        QString path;
        QDateTime createdAt, modifiedAt, savedAt;
        QStringList tags;
        QJsonObject extra;
    };
    struct Trash {
        QString filename, originalPath;
        QDateTime trashedAt, createdAt, modifiedAt;
        QStringList tags;
        QJsonObject extra;
    };

    explicit Sidecar(const QString &root) : m_root(root) {}

    QString path() const { return m_root + "/.edgemark/meta.json"; }
    bool exists() const;
    bool load(QString *error = nullptr);
    bool save(QString *error = nullptr);

    QString noteIdForPath(const QString &path) const;
    QString trashIdForFilename(const QString &filename) const;
    void renameFolder(const QString &from, const QString &to);
    void removeFolder(const QString &path);

    static QByteArray encode(const QJsonObject &object);
    static QJsonObject merged(const QJsonObject &base, const QJsonObject &ours, const QJsonObject &theirs);

    QMap<QString, Note> notes;
    QMap<QString, Trash> trash;
    QMap<QString, QString> folderColors;

private:
    bool apply(const QJsonObject &document, QString *error);

    QString m_root;
    QByteArray m_seen;
    QJsonObject m_extra;
    bool m_unreadable = false;
};
