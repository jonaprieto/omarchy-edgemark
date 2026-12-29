// Text rules for note files, ported from EdgeMark's NoteText.swift (GPL-3.0,
// Ender-Wang and Jonathan Prieto-Cubides). They decide file names and what is
// written back to disk, so they must agree with the Mac app exactly.
#pragma once

#include <QByteArray>
#include <QHash>
#include <QString>
#include <optional>

namespace NoteText {

struct FrontMatter {
    QHash<QString, QString> metadata;
    QString body;
    bool isYaml = true;
};

struct Heading {
    QString heading;
    QString separator;
    QString body;
};

int newlineLength(const QString &text, qsizetype pos);
QString firstLine(const QString &text);

std::optional<FrontMatter> frontMatter(const QString &text);
std::optional<FrontMatter> legacyFrontMatter(const QString &text);
QString strippingLegacyFrontMatter(const QString &text);
qsizetype frontMatterCloseLine(const QString &text);

QString title(const QString &content);
QString withTitle(const QString &content, const QString &title);
QString sanitizeForFilename(const QString &title, int maxBytes = 248);
Heading splitHeading(const QString &content);
QString joinHeading(const QString &heading, const QString &separator, const QString &body);

QString decodeLegacyEncoding(const QByteArray &data);
bool isWide(const QByteArray &data);
QString decode(const QByteArray &data);

QString safeAssetStem(const QString &stem);
QString safeAssetPath(const QString &path);

} // namespace NoteText
