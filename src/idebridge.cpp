// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#include "idebridge.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QUrl>
#include <QtEndian>

namespace {

constexpr qint64 maxMessage = 4 * 1024 * 1024;

QByteArray json(const QJsonObject &object) {
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

QJsonObject position(const QString &text, int index) {
    const QStringView before = QStringView(text).left(index);
    return {{"line", int(before.count('\n'))}, {"character", int(index - before.lastIndexOf('\n') - 1)}};
}

} // namespace

IdeBridge::IdeBridge(const QString &configDirectory, QObject *parent) : QObject(parent), m_config(configDirectory) {
    if (m_config.isEmpty()) m_config = qEnvironmentVariable("CLAUDE_CONFIG_DIR", QDir::homePath() + "/.claude");
    connect(&m_server, &QTcpServer::newConnection, this, [this] {
        while (QTcpSocket *socket = m_server.nextPendingConnection()) {
            m_clients.insert(socket, {});
            connect(socket, &QTcpSocket::readyRead, this, [this, socket] { read(socket); });
            connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
                m_clients.remove(socket);
                socket->deleteLater();
            });
        }
    });
}

IdeBridge::~IdeBridge() {
    stop();
}

void IdeBridge::start(const QString &workspace, bool create) {
    if (m_server.isListening() || (!create && !QDir(m_config).exists())) return;
    quint32 random[4];
    QRandomGenerator::system()->fillRange(random);
    m_token = QByteArray(reinterpret_cast<const char *>(random), sizeof random).toHex();
    if (!m_server.listen(QHostAddress::LocalHost)) return;
    const QString directory = m_config + "/ide";
    const auto ownerOnly = QFile::ReadOwner | QFile::WriteOwner;
    if (!QDir(directory).exists()) {
        QDir().mkpath(directory);
        QFile::setPermissions(directory, ownerOnly | QFile::ExeOwner);
    }
    m_lock = QString("%1/%2.lock").arg(directory).arg(m_server.serverPort());
    QFile lock(m_lock);
    if (!lock.open(QIODevice::WriteOnly, ownerOnly)) return stop();
    lock.write(json({{"pid", QCoreApplication::applicationPid()}, {"workspaceFolders", QJsonArray{QDir(workspace).canonicalPath()}},
                     {"ideName", "EdgeMark"}, {"transport", "ws"}, {"authToken", m_token}}));
}

void IdeBridge::stop() {
    if (!m_lock.isEmpty()) QFile::remove(m_lock);
    m_lock.clear();
    m_server.close();
    for (QTcpSocket *socket : m_clients.keys()) socket->abort();
}

void IdeBridge::read(QTcpSocket *socket) {
    if (!m_clients.contains(socket)) return;
    Client client = m_clients.take(socket);
    client.buffer += socket->readAll();
    const bool wasOpen = client.open;
    const bool healthy = client.buffer.size() <= maxMessage && (client.open || handshake(socket, client)) && (!client.open || frames(socket, client));
    m_clients.insert(socket, client);
    if (!healthy) return socket->disconnectFromHost();
    if (wasOpen || !client.open) return;
    if (!m_lastSelection.isEmpty()) send(socket, m_lastSelection);
    if (!m_pendingMention.isEmpty()) send(socket, m_pendingMention);
    m_pendingMention.clear();
}

bool IdeBridge::handshake(QTcpSocket *socket, Client &client) {
    const qsizetype end = client.buffer.indexOf("\r\n\r\n");
    if (end < 0) return client.buffer.size() < 16 * 1024;
    QHash<QByteArray, QByteArray> headers;
    for (const QByteArray &line : client.buffer.left(end).split('\n'))
        if (const qsizetype colon = line.indexOf(':'); colon > 0) headers.insert(line.left(colon).trimmed().toLower(), line.mid(colon + 1).trimmed());
    client.buffer.remove(0, end + 4);
    if (headers.value("x-claude-code-ide-authorization") != m_token.toLatin1() || headers.value("sec-websocket-key").isEmpty()) {
        socket->write("HTTP/1.1 401 Unauthorized\r\nContent-Length: 0\r\n\r\n");
        return false;
    }
    const QByteArray accept = QCryptographicHash::hash(headers.value("sec-websocket-key") + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11",
                                                       QCryptographicHash::Sha1).toBase64();
    QByteArray response = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: " + accept + "\r\n";
    for (const QByteArray &protocol : headers.value("sec-websocket-protocol").split(','))
        if (protocol.trimmed() == "mcp") response += "Sec-WebSocket-Protocol: mcp\r\n";
    socket->write(response + "\r\n");
    client.open = true;
    return true;
}

bool IdeBridge::frames(QTcpSocket *socket, Client &client) {
    while (client.buffer.size() >= 2) {
        const auto *bytes = reinterpret_cast<const uchar *>(client.buffer.constData());
        const bool last = bytes[0] & 0x80;
        const quint8 opcode = bytes[0] & 0x0F;
        if (!(bytes[1] & 0x80)) return false;
        quint64 length = bytes[1] & 0x7F;
        qsizetype header = 2;
        if (length == 126) header = 4;
        if (length == 127) header = 10;
        if (client.buffer.size() < header + 4) return true;
        if (length == 126) length = qFromBigEndian<quint16>(bytes + 2);
        else if (length == 127) length = qFromBigEndian<quint64>(bytes + 2);
        if (length > quint64(maxMessage)) return false;
        const qsizetype size = header + 4 + qsizetype(length);
        if (client.buffer.size() < size) return true;
        QByteArray payload = client.buffer.mid(header + 4, qsizetype(length));
        for (qsizetype i = 0; i < payload.size(); ++i) payload[i] = char(payload[i] ^ client.buffer[header + i % 4]);
        client.buffer.remove(0, size);
        if (opcode == 8) return false;
        if (opcode == 9) send(socket, payload, 10);
        if (opcode > 2) continue;
        client.message += payload;
        if (client.message.size() > maxMessage) return false;
        if (!last) continue;
        if (const QByteArray answer = reply(client.message); !answer.isEmpty()) send(socket, answer);
        client.message.clear();
    }
    return true;
}

void IdeBridge::send(QTcpSocket *socket, const QByteArray &payload, quint8 opcode) {
    QByteArray frame(1, char(0x80 | opcode));
    if (payload.size() < 126) {
        frame += char(payload.size());
    } else {
        const bool wide = payload.size() > 0xFFFF;
        frame += char(wide ? 127 : 126);
        for (int shift = wide ? 56 : 8; shift >= 0; shift -= 8) frame += char(quint64(payload.size()) >> shift & 0xFF);
    }
    socket->write(frame + payload);
}

void IdeBridge::selection(const QString &text, int start, int end, const QString &path) {
    if (!m_server.isListening()) return;
    m_lastSelection = selectionMessage(text, start, end, path);
    for (auto it = m_clients.cbegin(); it != m_clients.cend(); ++it)
        if (it->open) send(it.key(), m_lastSelection);
}

void IdeBridge::mention(const QString &text, int start, int end, const QString &path) {
    const QByteArray message = mentionMessage(text, start, end, path);
    bool sent = false;
    for (auto it = m_clients.cbegin(); it != m_clients.cend(); ++it) {
        if (!it->open) continue;
        send(it.key(), message);
        sent = true;
    }
    if (!sent) m_pendingMention = message;
}

QByteArray IdeBridge::reply(const QByteArray &data) {
    const QJsonObject message = QJsonDocument::fromJson(data).object();
    if (!message.contains("id") || !message.contains("method")) return {};
    const QString method = message["method"].toString(), tool = message["params"].toObject()["name"].toString();
    QJsonObject result;
    if (method == "initialize") {
        result = {{"protocolVersion", "2024-11-05"}, {"capabilities", QJsonObject{{"tools", QJsonObject{{"listChanged", true}}}}},
                  {"serverInfo", QJsonObject{{"name", "edgemark"}, {"version", QCoreApplication::applicationVersion()}}}};
    } else if (method == "tools/list") {
        result = {{"tools", QJsonArray()}};
    } else if (method == "tools/call" && tool == "getDiagnostics") {
        result = {{"content", QJsonArray{QJsonObject{{"type", "text"}, {"text", "[]"}}}}};
    } else if (method != "ping") {
        const QString name = tool.isEmpty() ? method : method + " " + tool;
        return json({{"jsonrpc", "2.0"}, {"id", message["id"]},
                     {"error", QJsonObject{{"code", -32601}, {"message", "EdgeMark does not support " + name}}}});
    }
    return json({{"jsonrpc", "2.0"}, {"id", message["id"]}, {"result", result}});
}

QByteArray IdeBridge::selectionMessage(const QString &text, int start, int end, const QString &path) {
    start = std::clamp(start, 0, int(text.size()));
    end = std::clamp(end, start, int(text.size()));
    const QJsonObject range{{"start", position(text, start)}, {"end", position(text, end)}, {"isEmpty", start == end}};
    return json({{"jsonrpc", "2.0"}, {"method", "selection_changed"},
                 {"params", QJsonObject{{"text", text.mid(start, end - start)}, {"filePath", path},
                                        {"fileUrl", QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded)}, {"selection", range}}}});
}

QByteArray IdeBridge::mentionMessage(const QString &text, int start, int end, const QString &path) {
    QJsonObject parameters{{"filePath", path}};
    end = std::clamp(end, 0, int(text.size()));
    if (end > start) {
        const int first = position(text, start)["line"].toInt();
        const QJsonObject last = position(text, end);
        const int line = last["line"].toInt();
        parameters["lineStart"] = first;
        parameters["lineEnd"] = last["character"].toInt() == 0 && line > first ? line - 1 : line;
    }
    return json({{"jsonrpc", "2.0"}, {"method", "at_mentioned"}, {"params", parameters}});
}
