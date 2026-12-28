// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#pragma once

#include <QHash>
#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>

class IdeBridge : public QObject {
    Q_OBJECT

public:
    explicit IdeBridge(const QString &configDirectory = {}, QObject *parent = nullptr);
    ~IdeBridge() override;

    void start(const QString &workspace, bool create = false);
    void stop();
    quint16 port() const { return m_server.serverPort(); }
    QString token() const { return m_token; }

    void selection(const QString &text, int start, int end, const QString &path);
    void mention(const QString &text, int start, int end, const QString &path);

    static QByteArray reply(const QByteArray &message);
    static QByteArray selectionMessage(const QString &text, int start, int end, const QString &path);
    static QByteArray mentionMessage(const QString &text, int start, int end, const QString &path);

private:
    struct Client {
        QByteArray buffer, message;
        bool open = false;
    };
    void read(QTcpSocket *socket);
    bool handshake(QTcpSocket *socket, Client &client);
    bool frames(QTcpSocket *socket, Client &client);
    static void send(QTcpSocket *socket, const QByteArray &payload, quint8 opcode = 1);

    QString m_config, m_token, m_lock;
    QTcpServer m_server;
    QHash<QTcpSocket *, Client> m_clients;
    QByteArray m_lastSelection, m_pendingMention;
};
