#include <QtTest>

#include "age.h"

namespace {
const QString secretKey = "AGE-SECRET-KEY-1GFPYYSJZGFPYYSJZGFPYYSJZGFPYYSJZGFPYYSJZGFPYYSJZGFPQ4EGAEX";
const QString publicKey = "age1zvkyg2lqzraa2lnjvqej32nkuu0ues2s82hzrye869xeexvn73equnujwj";
const Age::Identity identity = *Age::Identity::parse(secretKey);

QByteArray body(const QByteArray &armored) {
    QByteArrayList lines = armored.trimmed().split('\n');
    lines.removeFirst();
    lines.removeLast();
    return QByteArray::fromBase64(lines.join());
}

QByteArray armor(const QByteArray &file) {
    const QByteArray text = file.toBase64();
    QByteArray result = "-----BEGIN AGE ENCRYPTED FILE-----\n";
    for (qsizetype i = 0; i < text.size(); i += 64) result += text.mid(i, 64) + "\n";
    return result + "-----END AGE ENCRYPTED FILE-----\n";
}

Age::Error errorOf(const QByteArray &armored) {
    Age::Error error;
    Age::decrypt(armored, identity, &error);
    return error;
}
} // namespace

class AgeTests : public QObject {
    Q_OBJECT

private slots:
    void keysMatchTheSpecification() {
        QCOMPARE(identity.text(), secretKey);
        QCOMPARE(identity.recipient().text(), publicKey);
        QVERIFY(!Age::Recipient::parse(QString(publicKey).replace("zvkyg", "zvkyh")));
        QVERIFY(!Age::Recipient::parse(secretKey));
        QVERIFY(!Age::Identity::parse(publicKey));
        QVERIFY(!Age::Identity::parse("Age-secret-key-1" + secretKey.mid(16)));
        QVERIFY(!Age::Identity::parse(""));
        const Age::Identity made = Age::Identity::generate();
        QCOMPARE(Age::Identity::parse(" " + made.text() + "\n")->recipient(), made.recipient());
    }

    void bech32Vectors() {
        QCOMPARE(Bech32::decode("A12UEL5L")->first, "a");
        QVERIFY(!Bech32::decode("A12UEL5M"));
        QVERIFY(!Bech32::decode("A12uEL5L"));
        QVERIFY(!Bech32::decode("nothing"));
        QCOMPARE(Bech32::encode("a", {}), "a12uel5l");
    }

    void opensAFileTheAgeToolWrote() {
        const QByteArray file = "-----BEGIN AGE ENCRYPTED FILE-----\n"
                                "YWdlLWVuY3J5cHRpb24ub3JnL3YxCi0+IFgyNTUxOSBsN0xlbzNmVWRTT3BnT3Ra\n"
                                "S1RURVo4Qzlud2d6bzRpNlVETGZPTVFJdDJRCncvS0MvZ1N2VnVTNUFxdEZoRVNs\n"
                                "ck1FVVdYa0VEcTR6aGZTN1NxcWNvNWMKLS0tIG9sRHVZRHVxWUdIUjcxLytzQ3RZ\n"
                                "bGxjQ29YWFB3MnR2WVpRUGcvVE4rVTgKvSJS72X7bR4/6PZi5N40XWNp6G7sTrRx\n"
                                "TdqByLRp5RqO1BU+mDpoOfG8ZJmezVY4BCG4NkzkNmmkTwTpiepsvb8jOw==\n"
                                "-----END AGE ENCRYPTED FILE-----\n";
        QCOMPARE(*Age::decrypt(file, identity), "# Fixture\n\nWritten by the age CLI.\n");
    }

    void everyLengthRoundTrips() {
        QList<qsizetype> lengths{65535, 65536, 65537, 131072, 131089};
        for (qsizetype n = 0; n <= 200; ++n) lengths << n;
        for (const qsizetype length : lengths) {
            QByteArray plain(length, 'z');
            for (qsizetype i = 0; i < length; ++i) plain[i] = char(i * 31);
            const QByteArray armored = Age::encrypt(plain, identity.recipient());
            QVERIFY(Age::isArmored(armored) && !armored.contains("\n\n"));
            const auto opened = Age::decrypt(armored, identity);
            QVERIFY2(opened && *opened == plain, qPrintable(QString::number(length)));
        }
        QVERIFY(Age::encrypt("same", identity.recipient()) != Age::encrypt("same", identity.recipient()));
    }

    void damageIsRefused() {
        const QByteArray file = body(Age::encrypt("secret body", identity.recipient()));
        const qsizetype mac = file.indexOf("\n--- ") + 5;
        auto with = [&](auto change) {
            QByteArray copy = file;
            change(copy);
            return errorOf(armor(copy));
        };
        QCOMPARE(with([&](QByteArray &f) { f[mac] = f[mac] == 'A' ? 'B' : 'A'; }), Age::Error::BadHeaderMac);
        QCOMPARE(with([&](QByteArray &f) { f[f.size() - 1] = char(f.back() ^ 1); }), Age::Error::CorruptPayload);
        QCOMPARE(with([&](QByteArray &f) { f.chop(4); }), Age::Error::CorruptPayload);
        QVERIFY(with([&](QByteArray &f) { f[mac - 7] = f[mac - 7] == 'A' ? 'B' : 'A'; }) != Age::Error::None);
        QByteArray chunked = body(Age::encrypt(QByteArray(65541, 0), identity.recipient()));
        chunked.chop(21);
        QCOMPARE(errorOf(armor(chunked)), Age::Error::CorruptPayload);
        QCOMPARE(errorOf(Age::encrypt("x", Age::Identity::generate().recipient())), Age::Error::NoMatchingRecipient);
        QCOMPARE(errorOf(armor("age-encryption.org/v2\n-> X25519 abc\n\n--- abc\n")), Age::Error::UnsupportedVersion);
        for (const QByteArray &text : {QByteArray(), QByteArray("# A note\n"), armor("abc")}) QCOMPARE(errorOf(text), Age::Error::NotAgeFile);
    }
};

QTEST_APPLESS_MAIN(AgeTests)
#include "age_tests.moc"
