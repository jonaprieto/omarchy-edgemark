// Ported from EdgeMark's Note.swift and FileStorage.swift (GPL-3.0,
// Ender-Wang and Jonathan Prieto-Cubides).
#pragma once

#include <QCoreApplication>
#include <QDateTime>
#include <QList>
#include <QStringList>
#include <functional>
#include <optional>

#include "sidecar.h"

struct Note {
    QString id;
    QString title;
    QString content;
    QDateTime createdAt, modifiedAt, savedAt, trashedAt;
    QString folder;
    QStringList tags;
    QString savedFilename;
    bool encrypted = false;
    bool locked = false;
    QString lockError;

    bool isGist() const;
    bool isPlainText() const;
    QString filename() const;
    QString diskName() const { return savedFilename.isEmpty() ? filename() : savedFilename; }
    QString diskPath() const { return folder.isEmpty() ? diskName() : folder + "/" + diskName(); }
};

struct TrashedFolder {
    QString id, name, originalPath, directory;
    QDateTime trashedAt;
    QList<Note> notes;
};

class Vault {
    Q_DECLARE_TR_FUNCTIONS(Vault)

public:
    struct Crypto {
        std::function<bool()> unlocked = [] { return false; };
        std::function<std::optional<QString>(const QByteArray &, QString *)> decrypt;
        std::function<std::optional<QByteArray>(const QString &)> encrypt;
    };

    explicit Vault(const QString &root);

    QString root() const { return m_root; }
    QString trashRoot() const { return m_root + "/.trash"; }
    QString error() const { return m_error; }
    Sidecar &sidecar() { return m_sidecar; }
    Crypto crypto;
    std::function<void(const QString &)> onActivity;

    static const QStringList &tagNames();
    static bool isGistFolder(const QString &folder);
    static QString newId();

    bool open();
    QStringList folders() const;
    QList<Note> loadNotes();
    QList<Note> loadTrashedNotes();
    QList<TrashedFolder> loadTrashedFolders();
    std::optional<Note> reload(const Note &note);
    Note unlock(Note note);
    QDateTime modifiedOnDisk(const Note &note) const;
    bool changedOutside(const Note &note) const;

    bool write(Note &note);
    bool remove(const Note &note);
    bool move(Note &note, const QString &folder, const QString &filename = {});
    bool renameGistFile(Note &note, const QString &filename);
    bool trash(Note &note);
    bool restore(Note &note);
    bool removeTrashed(const Note &note);
    bool seal(Note &note);
    bool unseal(Note &note);

    bool createFolder(const QString &folder);
    bool renameFolder(const QString &from, const QString &to);
    bool trashFolder(const QString &folder);
    bool restoreFolder(const TrashedFolder &folder);
    bool removeTrashedFolder(const TrashedFolder &folder);

    std::optional<QString> saveImage(const QByteArray &data, const QString &extension, const Note &note);
    void cleanImages(const Note &note, const QStringList &otherBodies);
    QStringList assetFolders(const Note &note) const;
    QString unusedName(const QString &name, const QString &folder) const;

private:
    QString absolute(const QString &path) const { return m_root + "/" + path; }
    QString assetFolder(const QString &stem, const QString &folder, bool inTrash = false) const;
    bool fail(const QString &message);
    bool saveSidecar();
    void changed(const QString &path);
    bool writeFile(const QString &path, const QByteArray &data);
    bool writeBody(const Note &note, const QString &path);
    bool rename(const QString &from, const QString &to);
    void mergeFolder(const QString &from, const QString &to);
    bool relinkImages(Note &note, const QStringList &oldStems, const QString &newStem);
    bool catchUp(Note &note);
    void record(const Note &note);
    std::optional<QString> readText(const QString &path, const QString &folder);
    std::optional<Note> readNote(const QString &path, const QString &folder);
    Note makeNote(const QString &path, const QString &folder, const QString &text);
    void loadFolder(const QString &folder, QList<Note> &notes);
    void loadTree(const QString &directory, const QString &folder, QList<Note> &notes);
    void resolveDuplicates(QList<Note> &notes);

    QString m_root;
    QString m_error;
    Sidecar m_sidecar;
};
