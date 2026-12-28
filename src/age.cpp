// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#include "age.h"

#include <QList>
#include <sodium.h>

namespace {

constexpr qsizetype chunkSize = 64 * 1024, tagSize = 16, nonceSize = 16;
constexpr char versionLine[] = "age-encryption.org/v1", armorBegin[] = "-----BEGIN AGE ENCRYPTED FILE-----",
               armorEnd[] = "-----END AGE ENCRYPTED FILE-----";
constexpr QByteArrayView alphabet = "qpzry9x8gf2tvdw0s3jn54khce6mua7l";

const uchar *in(const QByteArray &bytes) {
    return reinterpret_cast<const uchar *>(bytes.constData());
}

uchar *out(QByteArray &bytes) {
    return reinterpret_cast<uchar *>(bytes.data());
}

QByteArray randomBytes(qsizetype size) {
    static const bool ready = sodium_init() >= 0;
    if (!ready) qFatal("libsodium failed to start");
    QByteArray bytes(size, Qt::Uninitialized);
    randombytes_buf(bytes.data(), size_t(size));
    return bytes;
}

quint32 polymod(const QByteArray &values) {
    constexpr quint32 generator[] = {0x3B6A57B2, 0x26508E6D, 0x1EA119FA, 0x3D4233DD, 0x2A1462B3};
    quint32 check = 1;
    for (const char value : values) {
        const quint32 top = check >> 25;
        check = (check & 0x1FFFFFF) << 5 ^ quint32(uchar(value));
        for (int i = 0; i < 5; ++i)
            if (top >> i & 1) check ^= generator[i];
    }
    return check;
}

QByteArray expand(const QByteArray &prefix) {
    QByteArray high, low;
    for (const char c : prefix) {
        high += char(c >> 5);
        low += char(c & 31);
    }
    return high + QByteArray(1, 0) + low;
}

std::optional<QByteArray> regroup(const QByteArray &input, int from, int to, bool pad) {
    quint32 bits = 0;
    int count = 0;
    QByteArray result;
    const quint32 mask = (1u << to) - 1;
    for (const char value : input) {
        bits = (bits << from | uchar(value)) & 0xFFFF;
        count += from;
        while (count >= to) {
            count -= to;
            result += char(bits >> count & mask);
        }
    }
    if (pad) {
        if (count > 0) result += char(bits << (to - count) & mask);
    } else if (count >= from || (bits << (to - count) & mask)) {
        return std::nullopt;
    }
    return result;
}

QByteArray hkdf(const QByteArray &secret, const QByteArray &salt, const QByteArray &info) {
    QByteArray extracted(crypto_kdf_hkdf_sha256_KEYBYTES, Qt::Uninitialized), derived(32, Qt::Uninitialized);
    crypto_kdf_hkdf_sha256_extract(out(extracted), in(salt), size_t(salt.size()), in(secret), size_t(secret.size()));
    crypto_kdf_hkdf_sha256_expand(out(derived), 32, info.constData(), size_t(info.size()), in(extracted));
    return derived;
}

QByteArray seal(const QByteArray &plain, const QByteArray &key, const QByteArray &nonce) {
    QByteArray sealed(plain.size() + tagSize, Qt::Uninitialized);
    crypto_aead_chacha20poly1305_ietf_encrypt(out(sealed), nullptr, in(plain), quint64(plain.size()), nullptr, 0, nullptr, in(nonce), in(key));
    return sealed;
}

std::optional<QByteArray> openSealed(const QByteArray &sealed, const QByteArray &key, const QByteArray &nonce) {
    if (sealed.size() < tagSize) return std::nullopt;
    QByteArray plain(sealed.size() - tagSize, Qt::Uninitialized);
    if (crypto_aead_chacha20poly1305_ietf_decrypt(out(plain), nullptr, nullptr, in(sealed), quint64(sealed.size()), nullptr, 0, in(nonce), in(key)))
        return std::nullopt;
    return plain;
}

QByteArray wrapKey(const QByteArray &secret, const QByteArray &share, const QByteArray &recipient) {
    return hkdf(secret, share + recipient, "age-encryption.org/v1/X25519");
}

QByteArray headerMac(const QByteArray &fileKey, const QByteArray &header) {
    const QByteArray key = hkdf(fileKey, {}, "header");
    QByteArray mac(crypto_auth_hmacsha256_BYTES, Qt::Uninitialized);
    crypto_auth_hmacsha256(out(mac), in(header), quint64(header.size()), in(key));
    return mac;
}

QByteArray streamNonce(quint64 counter, bool last) {
    QByteArray nonce(12, 0);
    for (int i = 0; i < 8; ++i) nonce[10 - i] = char(counter >> (8 * i) & 0xFF);
    nonce[11] = last ? 1 : 0;
    return nonce;
}

QByteArray base64(const QByteArray &data) {
    return data.toBase64(QByteArray::OmitTrailingEquals);
}

std::optional<QByteArray> fromBase64(const QByteArray &text) {
    const auto decoded = QByteArray::fromBase64Encoding(text, QByteArray::OmitTrailingEquals | QByteArray::AbortOnBase64DecodingErrors);
    if (!decoded || base64(*decoded) != text) return std::nullopt;
    return *decoded;
}

QByteArray wrapLines(const QByteArray &text, bool shortLastLine) {
    QByteArrayList lines;
    qsizetype from = 0;
    for (; text.size() - from >= 64; from += 64) lines << text.mid(from, 64);
    if (from < text.size() || shortLastLine) lines << text.mid(from);
    return lines.join('\n');
}

std::optional<QByteArray> dearmor(const QByteArray &armored) {
    QByteArrayList lines = armored.trimmed().replace("\r\n", "\n").split('\n');
    if (lines.size() < 3 || lines.takeFirst() != armorBegin || lines.takeLast() != armorEnd) return std::nullopt;
    for (qsizetype i = 0; i < lines.size(); ++i)
        if (i + 1 < lines.size() ? lines[i].size() != 64 : lines[i].isEmpty() || lines[i].size() > 64) return std::nullopt;
    const QByteArray body = lines.join();
    const auto decoded = QByteArray::fromBase64Encoding(body, QByteArray::AbortOnBase64DecodingErrors);
    if (!decoded || (*decoded).toBase64() != body) return std::nullopt;
    return *decoded;
}

struct Header {
    QList<std::pair<QByteArrayList, QByteArray>> stanzas;
    QByteArray signedPart, mac;
    qsizetype length = 0;
};

Age::Error parseHeader(const QByteArray &file, Header *header) {
    qsizetype position = 0;
    auto nextLine = [&]() -> std::optional<QByteArray> {
        const qsizetype end = file.indexOf('\n', position);
        if (end < 0) return std::nullopt;
        const QByteArray line = file.mid(position, end - position);
        position = end + 1;
        return line;
    };
    const auto version = nextLine();
    if (!version || !version->startsWith("age-encryption.org/")) return Age::Error::NotAgeFile;
    if (*version != versionLine) return Age::Error::UnsupportedVersion;
    while (true) {
        const qsizetype start = position;
        const auto line = nextLine();
        if (!line) return Age::Error::NotAgeFile;
        if (line->startsWith("--- ")) {
            const auto mac = fromBase64(line->mid(4));
            if (header->stanzas.isEmpty() || !mac || mac->size() != 32) return Age::Error::NotAgeFile;
            header->mac = *mac;
            header->signedPart = file.left(start + 3);
            header->length = position;
            return Age::Error::None;
        }
        const QByteArrayList arguments = line->mid(3).split(' ');
        if (!line->startsWith("-> ") || arguments.contains(QByteArray())) return Age::Error::NotAgeFile;
        QByteArray encoded;
        while (true) {
            const auto part = nextLine();
            if (!part || part->size() > 64) return Age::Error::NotAgeFile;
            encoded += *part;
            if (part->size() < 64) break;
        }
        const auto body = fromBase64(encoded);
        if (!body) return Age::Error::NotAgeFile;
        header->stanzas << std::pair(arguments, *body);
    }
}

std::optional<QByteArray> unwrap(const QByteArrayList &arguments, const QByteArray &body, const Age::Identity &identity) {
    if (arguments.size() != 2 || arguments[0] != "X25519" || body.size() != 32) return std::nullopt;
    const auto share = fromBase64(arguments[1]);
    QByteArray secret(32, Qt::Uninitialized);
    if (!share || share->size() != 32 || crypto_scalarmult(out(secret), in(identity.key), in(*share))) return std::nullopt;
    return openSealed(body, wrapKey(secret, *share, identity.recipient().key), QByteArray(12, 0));
}

} // namespace

QString Bech32::encode(const QString &prefix, const QByteArray &data) {
    const QByteArray name = prefix.toLatin1(), values = *regroup(data, 8, 5, true);
    const quint32 check = polymod(expand(name) + values + QByteArray(6, 0)) ^ 1;
    QByteArray text = name + "1";
    for (const char value : values) text += alphabet[uchar(value)];
    for (int i = 0; i < 6; ++i) text += alphabet[check >> (5 * (5 - i)) & 31];
    return QString::fromLatin1(text);
}

std::optional<std::pair<QString, QByteArray>> Bech32::decode(const QString &text) {
    const QString lower = text.toLower();
    const qsizetype separator = lower.lastIndexOf('1');
    if ((text != lower && text != text.toUpper()) || separator < 1 || lower.size() - separator < 7) return std::nullopt;
    for (const QChar c : lower)
        if (c < QChar(33) || c > QChar(126)) return std::nullopt;
    QByteArray values;
    for (const char c : lower.mid(separator + 1).toLatin1()) {
        const qsizetype index = alphabet.indexOf(c);
        if (index < 0) return std::nullopt;
        values += char(index);
    }
    if (polymod(expand(lower.left(separator).toLatin1()) + values) != 1) return std::nullopt;
    const auto data = regroup(values.chopped(6), 5, 8, false);
    return data ? std::optional(std::pair(lower.left(separator), *data)) : std::nullopt;
}

std::optional<Age::Recipient> Age::Recipient::parse(const QString &text) {
    const auto decoded = Bech32::decode(text.trimmed());
    if (!decoded || decoded->first != "age" || decoded->second.size() != 32) return std::nullopt;
    return Recipient{decoded->second};
}

QString Age::Recipient::text() const {
    return Bech32::encode("age", key);
}

Age::Identity Age::Identity::generate() {
    return {randomBytes(32)};
}

std::optional<Age::Identity> Age::Identity::parse(const QString &text) {
    const auto decoded = Bech32::decode(text.trimmed());
    if (!decoded || decoded->first != "age-secret-key-" || decoded->second.size() != 32) return std::nullopt;
    return Identity{decoded->second};
}

QString Age::Identity::text() const {
    return Bech32::encode("age-secret-key-", key).toUpper();
}

Age::Recipient Age::Identity::recipient() const {
    QByteArray result(32, Qt::Uninitialized);
    crypto_scalarmult_base(out(result), in(key));
    return {result};
}

bool Age::isArmored(const QByteArray &text) {
    return text.trimmed().startsWith(armorBegin);
}

QByteArray Age::encrypt(const QByteArray &plaintext, const Recipient &recipient) {
    const QByteArray fileKey = randomBytes(16), nonce = randomBytes(nonceSize);
    const Identity ephemeral = Identity::generate();
    const QByteArray share = ephemeral.recipient().key;
    QByteArray secret(32, Qt::Uninitialized);
    if (crypto_scalarmult(out(secret), in(ephemeral.key), in(recipient.key))) secret = randomBytes(32);

    QByteArray header = QByteArray(versionLine) + "\n-> X25519 " + base64(share) + "\n"
        + wrapLines(base64(seal(fileKey, wrapKey(secret, share, recipient.key), QByteArray(12, 0))), true) + "\n---";
    header += " " + base64(headerMac(fileKey, header)) + "\n";

    QByteArray file = header + nonce;
    const QByteArray key = hkdf(fileKey, nonce, "payload");
    quint64 counter = 0;
    qsizetype from = 0;
    do {
        const bool last = plaintext.size() - from <= chunkSize;
        file += seal(plaintext.mid(from, chunkSize), key, streamNonce(counter++, last));
        from += chunkSize;
    } while (from < plaintext.size());
    return QByteArray(armorBegin) + "\n" + wrapLines(file.toBase64(), false) + "\n" + armorEnd + "\n";
}

std::optional<QByteArray> Age::decrypt(const QByteArray &armored, const Identity &identity, Error *error) {
    auto fail = [&](Error why) {
        if (error) *error = why;
        return std::nullopt;
    };
    if (error) *error = Error::None;
    const auto file = dearmor(armored);
    if (!file) return fail(Error::NotAgeFile);
    Header header;
    if (const Error why = parseHeader(*file, &header); why != Error::None) return fail(why);
    std::optional<QByteArray> fileKey;
    for (const auto &[arguments, body] : header.stanzas)
        if ((fileKey = unwrap(arguments, body, identity))) break;
    if (!fileKey) return fail(Error::NoMatchingRecipient);
    if (sodium_memcmp(headerMac(*fileKey, header.signedPart).constData(), header.mac.constData(), 32)) return fail(Error::BadHeaderMac);

    const QByteArray payload = file->mid(header.length);
    if (payload.size() < nonceSize + tagSize) return fail(Error::CorruptPayload);
    const QByteArray key = hkdf(*fileKey, payload.left(nonceSize), "payload");
    QByteArray plaintext;
    quint64 counter = 0;
    for (qsizetype from = nonceSize; from < payload.size(); from += chunkSize + tagSize) {
        const QByteArray chunk = payload.mid(from, chunkSize + tagSize);
        if (chunk.size() == tagSize && counter > 0) return fail(Error::CorruptPayload);
        const auto opened = openSealed(chunk, key, streamNonce(counter++, from + chunk.size() == payload.size()));
        if (!opened) return fail(Error::CorruptPayload);
        plaintext += *opened;
    }
    return plaintext;
}
