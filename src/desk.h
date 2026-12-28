// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#pragma once

#include <QFont>
#include <QObject>
#include <QUrl>
#include <QVariantMap>

#include "filepicker.h"
#include "renderer.h"
#include "store.h"

class Desk : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool autostart READ autostart WRITE setAutostart NOTIFY autostartChanged)
    Q_PROPERTY(QStringList families READ families CONSTANT)
    Q_PROPERTY(QStringList monoFamilies READ monoFamilies CONSTANT)

public:
    Desk(Store *store, Settings *settings, Renderer *renderer, FilePicker *picker, const QString &autostartFile = {}, QObject *parent = nullptr);

    bool autostart() const;
    void setAutostart(bool on);
    QStringList families() const;
    QStringList monoFamilies() const;

    Q_INVOKABLE void copy(const QString &text);
    Q_INVOKABLE void copyRich(const QString &markdown);
    Q_INVOKABLE QString clipboardText() const;
    Q_INVOKABLE void open(const QString &url, const QString &folder = {});
    Q_INVOKABLE void reveal(const QString &path);
    Q_INVOKABLE QStringList pastedImages();
    Q_INVOKABLE QStringList droppedPng(const QByteArray &png);
    Q_INVOKABLE QStringList droppedImages(const QList<QUrl> &urls);

    Q_INVOKABLE void exportMarkdown(const QString &id);
    Q_INVOKABLE void exportPdf(const QString &id, const QString &paper, const QVariantMap &style);
    Q_INVOKABLE bool hasImages(const QString &id) const;
    QString writeMarkdown(const Note &note, const QString &target);

    Q_INVOKABLE void changeFolder();
    Q_INVOKABLE void addLocation();
    Q_INVOKABLE void useLocation(const QString &path, bool remember);
    Q_INVOKABLE void removeLocation(const QString &path);

    void notify(const QString &id, const QString &title, const QString &body);

signals:
    void autostartChanged();
    void noteWanted(const QString &id);
    void waitingChanged();

private slots:
    void notificationClicked(uint id, const QString &action);

private:
    const Note *find(const QString &id) const;

    Store *m_store;
    Settings *m_settings;
    Renderer *m_renderer;
    FilePicker *m_picker;
    QString m_autostart;
    QHash<uint, QString> m_notified;
};
