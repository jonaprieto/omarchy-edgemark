// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#pragma once

#include <QByteArray>
#include <QString>
#include <optional>
#include <utility>

namespace Bech32 {
QString encode(const QString &prefix, const QByteArray &data);
std::optional<std::pair<QString, QByteArray>> decode(const QString &text);
} // namespace Bech32

namespace Age {

enum class Error { None, NotAgeFile, UnsupportedVersion, NoMatchingRecipient, BadHeaderMac, CorruptPayload };

struct Recipient {
    QByteArray key;
    static std::optional<Recipient> parse(const QString &text);
    QString text() const;
    bool operator==(const Recipient &other) const { return key == other.key; }
};

struct Identity {
    QByteArray key;
    static Identity generate();
    static std::optional<Identity> parse(const QString &text);
    QString text() const;
    Recipient recipient() const;
};

bool isArmored(const QByteArray &text);
QByteArray encrypt(const QByteArray &plaintext, const Recipient &recipient);
std::optional<QByteArray> decrypt(const QByteArray &armored, const Identity &identity, Error *error = nullptr);

} // namespace Age
