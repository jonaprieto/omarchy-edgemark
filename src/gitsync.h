// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#pragma once

#include <QDateTime>
#include <QHash>
#include <QMutex>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <atomic>
#include <memory>

#include "gists.h"
#include "gitrepo.h"
#include "secretguard.h"

struct SyncOptions {
    bool enabled = true;
    int debounceSeconds = 120;
    int pullIntervalSeconds = 60;
    QString commitTemplate = "notes: {date}";
    bool pushOnQuit = true;
    bool syncGists = true;
    bool gistAutoPush = true;
    int gistDebounceSeconds = 10;
    QString account;
    bool guard = true;
    QSet<QString> allowedHashes;
    QSet<QString> hiddenGists;

    QString commitMessage(const QDateTime &now = QDateTime::currentDateTime()) const;
};
Q_DECLARE_METATYPE(SyncOptions)

struct SyncState {
    enum Kind { Off, Idle, Pending, Syncing, Held, Error, Conflict };
    Kind kind = Off;
    QStringList files;
    QString message;
    QDateTime lastSync;

    static SyncState aggregate(const QList<SyncState> &states);
};
Q_DECLARE_METATYPE(SyncState)

class GitSync : public QObject {
    Q_OBJECT

public:
    explicit GitSync(QObject *parent = nullptr);

    SecretGuard::Scorer scorer;
    Gists::Service gists = Gists::github();
    int unitMs = 1000;

    SyncOptions options() const;
    SyncState state() const;
    SyncState stateOf(const QString &path) const;
    QHash<QString, QList<SecretGuard::Verdict>> held() const;
    QString guardStatus() const;
    bool active() const;
    QStringList repos() const;
    QString repoContaining(const QString &path) const;
    QString gistUrl(const QString &file) const;
    QHash<QString, Gists::Gist> knownGists() const;

public slots:
    void configure(const QString &root, const SyncOptions &options);
    void setOptions(const SyncOptions &options);
    void noteActivity(const QString &path);
    void pullAll(bool force = false);
    void commitAndPush(const QString &repo, int timeoutMs = 120000);
    void pushNow(const QString &path);
    void syncNow();
    int updateGists();
    void flush(int timeoutMs = 15000);
    void allowHeld(const QString &repo, const QString &path);

    QString connectRemote(const QString &url, const QString &branch);
    QString connectExisting(const QString &ownerRepo);
    QString createPrivateRepo(const QString &name);
    QList<SecretGuard::Verdict> checkBeforePublish(const QString &file, bool strict);
    QString publishGist(const QString &file, const QString &description, bool isPublic, QString *directory);
    QString deleteGist(const QString &directory);
    QString hideGist(const QString &directory);

signals:
    void stateChanged();
    void optionsChanged(const SyncOptions &options);
    void pullFinished(bool changed);

private:
    struct Entry {
        SyncState state{SyncState::Idle, {}, {}, {}};
        QList<SecretGuard::Verdict> held;
        QDateTime lastSync;
        bool dated = false;
        std::unique_ptr<QTimer> timer;
    };
    using EntryPtr = std::shared_ptr<Entry>;

    EntryPtr entry(const QString &repo) const;
    QStringList gistRepos() const;
    void setState(const EntryPtr &entry, const SyncState &state);
    SyncState settled(const EntryPtr &entry) const;
    void refresh();
    bool paused(const GitRepo &repo, const EntryPtr &entry);
    void failed(const GitRepo &repo, const EntryPtr &entry, const Shell::Result &result);
    std::optional<bool> guardStaged(const GitRepo &repo, const EntryPtr &entry);
    bool pull(const QString &path);
    int discoverGists();
    QString cloneGist(const Gists::Gist &gist);
    QString discardGist(const QString &directory);
    QString ensureRepo(bool writeIgnore);

    mutable QRecursiveMutex m_mutex;
    QString m_root;
    SyncOptions m_options;
    mutable QHash<QString, EntryPtr> m_entries;
    QSet<QString> m_detached;
    QHash<QString, Gists::Gist> m_known;
    int m_found = 0;
    QString m_guardStatus;
    QDateTime m_lastPull, m_lastDiscovery;
    bool m_reloadOwed = false;
};
