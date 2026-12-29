// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#pragma once

#include <QPointer>
#include <QThread>
#include <QThreadPool>
#include <QTimer>

#include "age.h"
#include "gitsync.h"
#include "idebridge.h"
#include "keyring.h"
#include "rows.h"
#include "settings.h"
#include "tasks.h"
#include "vault.h"

class Store : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString page READ page NOTIFY pageChanged)
    Q_PROPERTY(QString direction READ direction NOTIFY pageChanged)
    Q_PROPERTY(QString folder READ folder NOTIFY pageChanged)
    Q_PROPERTY(QVariantMap note READ note NOTIFY noteChanged)
    Q_PROPERTY(Rows *rows READ rows CONSTANT)
    Q_PROPERTY(Rows *results READ results CONSTANT)
    Q_PROPERTY(Rows *trash READ trash CONSTANT)
    Q_PROPERTY(Rows *todos READ todos CONSTANT)
    Q_PROPERTY(Rows *versions READ versions CONSTANT)
    Q_PROPERTY(QVariantMap selection READ selection NOTIFY selectionChanged)
    Q_PROPERTY(int selectionCount READ selectionCount NOTIFY selectionChanged)
    Q_PROPERTY(bool selecting READ selecting NOTIFY selectionChanged)
    Q_PROPERTY(QStringList folders READ folders NOTIFY foldersChanged)
    Q_PROPERTY(QStringList usedTags READ usedTags NOTIFY foldersChanged)
    Q_PROPERTY(QStringList tagFilter READ tagFilter WRITE setTagFilter NOTIFY tagFilterChanged)
    Q_PROPERTY(QVariantMap conflict READ conflict NOTIFY conflictChanged)
    Q_PROPERTY(bool changedOutside READ changedOutside NOTIFY changedOutsideChanged)
    Q_PROPERTY(QVariantMap sync READ sync NOTIFY syncChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool encryptionReady READ encryptionReady NOTIFY keyChanged)
    Q_PROPERTY(bool unlocked READ unlocked NOTIFY keyChanged)
    Q_PROPERTY(QString problem READ problem NOTIFY problemChanged)

public:
    Store(Settings *settings, Keyring *keyring, IdeBridge *bridge = nullptr, QObject *parent = nullptr);
    ~Store() override;

    QString page() const { return m_page; }
    QString direction() const { return m_direction; }
    QString folder() const { return m_folder; }
    QVariantMap note() const;
    Rows *rows() { return &m_rows; }
    Rows *results() { return &m_results; }
    Rows *trash() { return &m_trash; }
    Rows *todos() { return &m_todos; }
    Rows *versions() { return &m_versions; }
    QVariantMap selection() const;
    int selectionCount() const { return int(m_selection.size()); }
    bool selecting() const { return m_explicit && !m_selection.isEmpty(); }
    QStringList folders() const;
    QStringList usedTags() const;
    QStringList tagFilter() const { return m_tagFilter; }
    void setTagFilter(const QStringList &tags);
    QVariantMap conflict() const;
    bool changedOutside() const { return !m_outside.isEmpty(); }
    QVariantMap sync() const { return m_syncState; }
    bool busy() const { return m_busy > 0; }
    bool encryptionReady() const { return !m_settings->value("recipient").toString().isEmpty(); }
    bool unlocked() const { return m_identity.has_value(); }
    QString problem() const { return m_problem; }

    const QList<Note> &notes() const { return m_notes; }
    Vault &vault() { return *m_vault; }
    GitSync *gitSync() { return m_sync; }

    Q_INVOKABLE void openRoot(const QString &path);
    Q_INVOKABLE void shown();
    Q_INVOKABLE void hidden();
    Q_INVOKABLE void reload();
    void quit();

    Q_INVOKABLE void goHome();
    Q_INVOKABLE void goBack();
    Q_INVOKABLE void openFolder(const QString &folder);
    Q_INVOKABLE void openNote(const QString &id, bool fromSearch = false);
    Q_INVOKABLE void openTrash();
    Q_INVOKABLE void openTodos();
    Q_INVOKABLE void openToday();
    Q_INVOKABLE void openTodo(const QString &path);
    Q_INVOKABLE void step(int direction);

    Q_INVOKABLE void click(const QString &key, int modifiers, bool onIcon);
    Q_INVOKABLE bool moveCursor(int direction, bool extend);
    Q_INVOKABLE bool openSelected();
    Q_INVOKABLE void selectOnly(const QString &key);
    Q_INVOKABLE void selectKeys(const QStringList &keys);
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE QString selectedPaths() const;
    Q_INVOKABLE QString cursor() const { return m_cursor; }

    Q_INVOKABLE QString createNote(const QString &folder, const QString &text = {});
    Q_INVOKABLE void edit(const QString &id, const QString &content);
    Q_INVOKABLE bool rename(const QString &key, const QString &name);
    Q_INVOKABLE bool nameTaken(const QString &key, const QString &name) const;
    Q_INVOKABLE void toggleTag(const QString &tag, const QStringList &keys);
    Q_INVOKABLE QString tagState(const QString &tag, const QStringList &keys) const;
    Q_INVOKABLE void moveTo(const QStringList &keys, const QString &folder);
    Q_INVOKABLE bool canMove(const QString &key, const QString &folder) const;
    Q_INVOKABLE void resolveConflict(const QString &answer, bool all);
    Q_INVOKABLE bool createFolder(const QString &parent, const QString &name);
    Q_INVOKABLE QString unusedFolderName(const QString &parent, const QString &base) const;
    Q_INVOKABLE bool groupNotes(const QString &first, const QString &second, const QString &name);
    Q_INVOKABLE void setFolderColor(const QString &folder, const QString &color);
    Q_INVOKABLE void resolveOutsideChange(bool keepMine);
    Q_INVOKABLE void save();
    Q_INVOKABLE QString saveImage(const QByteArray &data, const QString &extension);

    Q_INVOKABLE void trashItems(const QStringList &keys);
    Q_INVOKABLE void answerGistTrash(const QString &answer);
    Q_INVOKABLE void restore(const QString &key);
    Q_INVOKABLE void deleteForever(const QString &key);
    Q_INVOKABLE void emptyTrash();

    Q_INVOKABLE void search(const QString &query);
    Q_INVOKABLE QVariantMap peek(const QString &key) const;
    Q_INVOKABLE void tick(const QString &path, int line);
    Q_INVOKABLE QString plainText(const QString &markdown) const;
    Q_INVOKABLE QString pathOf(const QString &key) const;
    Q_INVOKABLE QString contentOf(const QString &id) const;

    Q_INVOKABLE void loadHistory();
    Q_INVOKABLE void showVersion(int index);
    Q_INVOKABLE void restoreVersion(int index);

    Q_INVOKABLE void syncNow();
    Q_INVOKABLE void updateGists();
    Q_INVOKABLE QString gistLink(const QString &id) const;
    Q_INVOKABLE void pushOpenGist();
    Q_INVOKABLE void allowHeld(const QString &repo, const QString &path);
    Q_INVOKABLE void findAccounts();
    Q_INVOKABLE void connectExisting(const QString &repo);
    Q_INVOKABLE void createRepo(const QString &name);
    Q_INVOKABLE void unhideGist(const QString &id);
    Q_INVOKABLE void publish(const QString &id, bool isPublic, bool anyway = false);
    Q_INVOKABLE QString fixCommands() const;
    Q_INVOKABLE void saveGuardKey(const QString &key);

    Q_INVOKABLE void unlock();
    Q_INVOKABLE void lock();
    Q_INVOKABLE QString generateKey() const { return Age::Identity::generate().text(); }
    Q_INVOKABLE bool isKey(const QString &key) const { return Age::Identity::parse(key).has_value(); }
    Q_INVOKABLE bool replacesKey(const QString &key) const;
    Q_INVOKABLE void useKey(const QString &key, const QString &place = "keyring", const QString &vault = {}, const QString &item = {});
    Q_INVOKABLE bool passAvailable() const;
    Q_INVOKABLE void findPassKey(const QString &vault, const QString &item);
    Q_INVOKABLE QString recoveryKey() const { return m_identity ? m_identity->text() : QString(); }
    Q_INVOKABLE void encrypt(const QString &id);
    Q_INVOKABLE void decryptForever(const QString &id);

    Q_INVOKABLE QVariantList reminderOptions() const;
    Q_INVOKABLE void remind(const QString &id, const QString &option);
    Q_INVOKABLE void suggestReminder(const QString &id);
    Q_INVOKABLE void remindAt(const QString &id, const QDateTime &at);
    Q_INVOKABLE void cancelReminder(const QString &id);
    Q_INVOKABLE bool hasReminder(const QString &id) const;
    void checkReminders(const QDateTime &now = QDateTime::currentDateTime());

    Q_INVOKABLE void shareSelection(const QString &text, int start, int end);
    Q_INVOKABLE void sendToClaude(const QString &text, int start, int end);

signals:
    void pageChanged();
    void noteChanged();
    void editorReload(const QString &content);
    void flushEditor();
    void selectionChanged();
    void foldersChanged();
    void tagFilterChanged();
    void conflictChanged();
    void changedOutsideChanged();
    void syncChanged();
    void busyChanged();
    void keyChanged();
    void problemChanged();
    void toast(const QString &text, bool isError);
    void gistTrashAsked(const QStringList &names);
    void publishHeld(const QString &id, bool isPublic, const QStringList &reasons);
    void published(const QString &url);
    void accountsFound(const QStringList &accounts);
    void connected(const QString &error);
    void versionShown(int index, const QVariantList &lines);
    void keySaved(const QString &error);
    void encryptionNeeded(const QString &id);
    void reminderSuggested(const QString &id, const QString &option);
    void passKeyFound(const QString &key, const QString &error);
    void reminderDue(const QString &id, const QString &title, const QString &body);

private:
    struct PendingMove {
        QString key, folder;
    };
    Note *find(const QString &id);
    const Note *find(const QString &id) const;
    static bool isFolderKey(const QString &key) { return key.startsWith("folder:"); }
    static QString nameIn(const QString &key) { return key.mid(key.indexOf(':') + 1); }
    void go(const QString &page, const QString &direction);
    void load();
    void refresh();
    void refreshTrash();
    void refreshSearch();
    void refreshTodos();
    QVariantMap noteRow(const Note &note) const;
    QVariantMap folderRow(const QString &folder) const;
    QList<const Note *> stepOrder() const;
    QString listedFolder(const Note &note) const;
    void markDirty(const QString &id);
    bool writeOne(Note &note);
    void closeNote();
    void checkDisk();
    void noticeDisk();
    void settle();
    void saveOrCopy();
    void cleanImages(const Note &note);
    void removeForever(const QString &key);
    QByteArray fingerprint() const;
    bool canHold(const Note &note, const QString &folder) const;
    bool titleTaken(const QString &title, const QString &folder, const QString &exceptId) const;
    bool folderExists(const QString &path) const;
    bool moveNow(const PendingMove &move, const QString &answer);
    void trashPlanned(const GistTrash::Plan &plan);
    void forgetFolder(const QString &folder);
    void complain(const QString &text);
    void setProblem(const QString &text);
    void setSync(const QVariantMap &state);
    QString repoOf(const Note &note) const;
    QString gistUrl(const Note &note) const;
    void withKey(const std::function<void()> &then);
    void touchKey();
    void scheduleReminders();
    void storeReminders(const QVariantMap &reminders);

    template <typename Work, typename Then> void onSync(Work work, Then then);
    template <typename Work, typename Then> void inBackground(Work work, Then then);
    void setBusy(int change);

    Settings *m_settings;
    Keyring *m_keyring;
    IdeBridge *m_bridge;
    std::unique_ptr<Vault> m_vault;
    QList<Note> m_notes, m_trashed;
    QList<TrashedFolder> m_trashedFolders;
    QStringList m_folders;
    QSet<QString> m_singleGists;

    QString m_page = "home", m_direction = "none", m_folder, m_open, m_before = "home", m_query;
    Rows m_rows, m_results, m_trash, m_todos, m_versions;
    QStringList m_selection, m_tagFilter;
    QString m_anchor, m_cursor;
    bool m_explicit = false;

    QSet<QString> m_dirty;
    QTimer m_saveTimer, m_idleTimer, m_reminderTimer;
    bool m_owesReload = false;
    QString m_outside, m_problem;
    QByteArray m_fingerprint;
    bool m_diskChanged = false;
    QList<PendingMove> m_moves;
    GistTrash::Plan m_gistPlan;
    QList<GitRepo::Version> m_history;
    QString m_historyRepo;

    std::optional<Age::Identity> m_identity;
    int m_lockCount = 0;
    mutable QHash<QString, QString> m_gistUrls;

    QThread m_thread;
    QThreadPool m_pool;
    GitSync *m_sync;
    QVariantMap m_syncState;
    int m_busy = 0;
};
