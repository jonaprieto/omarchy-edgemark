// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#pragma once

#include <QQmlPropertyMap>
#include <QSettings>

#include "gitsync.h"

class Settings : public QQmlPropertyMap {
    Q_OBJECT

public:
    explicit Settings(const QString &file = {}, QObject *parent = nullptr);

    void set(const QString &key, const QVariant &value);
    Q_INVOKABLE QVariant defaultValue(const QString &key) const;
    Q_INVOKABLE void put(const QString &key, const QVariant &value) { set(key, value); }
    Q_INVOKABLE void reset(const QString &key) { set(key, defaultValue(key)); }

    SyncOptions syncOptions() const;
    void storeSyncOptions(const SyncOptions &options);

signals:
    void edited(const QString &key);

protected:
    QVariant updateValue(const QString &key, const QVariant &input) override;

private:
    static QVariant sane(const QString &key, const QVariant &value, const QVariant &fallback);
    void store(const QString &key, const QVariant &value);

    QSettings m_file;
};
