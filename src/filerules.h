// Naming and content rules for note files, ported from EdgeMark's
// EncryptedFileName, EncryptedTags, ImageCleanup, GistTextFile and ListOrder
// (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QStringList>
#include <optional>

namespace FileRules {

QString extension(const QString &fileName);
QString withoutExtension(const QString &fileName);

bool isEncrypted(const QString &fileName);
QString plainName(const QString &fileName);
bool isEncryptedMarkdown(const QString &fileName);
QString stem(const QString &fileName);
QString lockedTitle(const QString &fileName, bool inTrash);

struct Tagged {
    QStringList tags;
    QString text;
};
QString embedTags(const QStringList &tags, const QString &text);
Tagged extractTags(const QString &payload);

QStringList orphanedImages(const QStringList &names, const QString &body, const QStringList &otherBodies);

constexpr qint64 maxGistBytes = 1024 * 1024;
bool isEditableGistText(const QString &name, const QByteArray &data);
bool isEditableGistFile(const QString &path);
std::optional<QString> decodeUtf8(const QByteArray &data);
QString renamedGistFile(const QString &typed, const QString &extension);

struct Row {
    QString name;
    QDateTime date;
};
bool precedes(const Row &a, const Row &b, bool byName, bool ascending);

} // namespace FileRules
