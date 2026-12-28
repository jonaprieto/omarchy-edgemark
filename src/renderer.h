// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#pragma once

#include <QHash>
#include <QObject>
#include <QProcess>
#include <QVariantMap>
#include <functional>

class Renderer : public QObject {
    Q_OBJECT

public:
    explicit Renderer(const QString &program = {}, const QString &cache = {}, QObject *parent = nullptr);
    ~Renderer() override;

    Q_INVOKABLE void draw(const QString &kind, const QString &source, const QVariantMap &style);
    void pdf(const QString &markdown, const QString &folder, const QString &paper, const QVariantMap &style,
             const std::function<void(const QByteArray &pdf, const QString &error)> &done);

signals:
    void drawn(const QString &kind, const QString &source, const QString &url, int width, int height, const QString &error);

private:
    using Done = std::function<void(const QVariantMap &)>;
    void send(QVariantMap job, int timeoutMs, const Done &done);
    void finish(const QString &id, const QVariantMap &result);

    QString m_program, m_cache;
    QProcess *m_process = nullptr;
    QByteArray m_output;
    QHash<QString, Done> m_waiting;
    int m_next = 0;
};
