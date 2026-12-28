#include "filerules.h"

#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QStringDecoder>

namespace FileRules {
namespace {

const QString ageSuffix = QStringLiteral(".age");
const QString tagPrefix = QStringLiteral("<!-- edgemark-tags: ");
const QString tagSuffix = QStringLiteral(" -->");

QSet<QString> words(const char *list) {
    const QStringList split = QString::fromLatin1(list).split(' ', Qt::SkipEmptyParts);
    return {split.begin(), split.end()};
}

const QSet<QString> &textExtensions() {
    static const QSet<QString> set = words(
        "agda lagda lean ex exs heex sol rs py json txt text swift sh bash zsh fish js mjs cjs jsx ts tsx c h "
        "cpp cc cxx hpp hh go hs lhs ml mli nix yaml yml toml html htm css scss xml svg csv tsv sql rb java "
        "kt kts scala clj el lisp scm rkt lua pl r jl dart zig v idr elm erl hrl fs fsx cs php tex bib org "
        "rst adoc ini cfg conf env diff patch log graphql proto vim markdown ipynb");
    return set;
}

const QSet<QString> &binaryExtensions() {
    static const QSet<QString> set = words(
        "png jpg jpeg gif webp heic bmp tiff ico icns pdf zip gz tgz bz2 xz 7z rar tar dmg pkg exe dll so dylib "
        "o a class jar wasm mp3 mp4 mov m4a wav ogg flac ttf otf woff woff2 sqlite db bin");
    return set;
}

bool isGistCandidate(const QString &name, qint64 size) {
    if (name.isEmpty() || name.startsWith('.') || size > maxGistBytes) return false;
    const QString ext = extension(name).toLower();
    return ext != "md" && !binaryExtensions().contains(ext);
}

std::optional<Tagged> splitTags(const QString &payload) {
    const qsizetype newline = payload.indexOf('\n');
    if (newline < 0) return std::nullopt;
    QString line = payload.left(newline);
    if (line.endsWith('\r')) line.chop(1);
    if (!line.startsWith(tagPrefix) || !line.endsWith(tagSuffix) || line.size() < tagPrefix.size() + tagSuffix.size())
        return std::nullopt;
    const QString body = line.mid(tagPrefix.size(), line.size() - tagPrefix.size() - tagSuffix.size());
    return Tagged{body.isEmpty() ? QStringList() : body.split(", "), payload.mid(newline + 1)};
}

} // namespace

QString extension(const QString &fileName) {
    const qsizetype dot = fileName.lastIndexOf('.');
    return dot > 0 ? fileName.mid(dot + 1) : QString();
}

QString withoutExtension(const QString &fileName) {
    return extension(fileName).isEmpty() ? fileName : fileName.left(fileName.lastIndexOf('.'));
}

bool isEncrypted(const QString &fileName) {
    return fileName.size() > ageSuffix.size() && fileName.endsWith(ageSuffix);
}

QString plainName(const QString &fileName) {
    return isEncrypted(fileName) ? fileName.chopped(ageSuffix.size()) : fileName;
}

bool isEncryptedMarkdown(const QString &fileName) {
    return isEncrypted(fileName) && extension(plainName(fileName)) == "md";
}

QString stem(const QString &fileName) {
    return withoutExtension(plainName(fileName));
}

QString lockedTitle(const QString &fileName, bool inTrash) {
    static const QRegularExpression id("^[0-9A-Fa-f]{8}(-[0-9A-Fa-f]{4}){3}-[0-9A-Fa-f]{12}_(?=.)");
    const QString name = stem(fileName);
    const auto match = id.match(name);
    return inTrash && match.hasMatch() ? name.mid(match.capturedLength()) : name;
}

QString embedTags(const QStringList &tags, const QString &text) {
    if (tags.isEmpty() && !splitTags(text)) return text;
    return tagPrefix + tags.join(", ") + tagSuffix + "\n" + text;
}

Tagged extractTags(const QString &payload) {
    return splitTags(payload).value_or(Tagged{{}, payload});
}

QStringList orphanedImages(const QStringList &names, const QString &body, const QStringList &otherBodies) {
    static const QRegularExpression image("^IMG-[A-Za-z0-9-]+\\.[A-Za-z0-9]+\\z");
    QStringList orphans;
    for (const QString &name : names) {
        bool used = !image.match(name).hasMatch() || body.contains(name);
        for (qsizetype i = 0; !used && i < otherBodies.size(); ++i) used = otherBodies[i].contains(name);
        if (!used) orphans << name;
    }
    return orphans;
}

std::optional<QString> decodeUtf8(const QByteArray &data) {
    QStringDecoder decoder(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless | QStringDecoder::Flag::ConvertInitialBom);
    const QString text = decoder(data);
    return decoder.hasError() ? std::nullopt : std::optional(text);
}

bool isEditableGistText(const QString &name, const QByteArray &data) {
    if (!isGistCandidate(name, data.size()) || data.contains('\0') || !decodeUtf8(data)) return false;
    if (textExtensions().contains(extension(name).toLower())) return true;
    for (const char c : data) {
        const uchar byte = uchar(c);
        if (byte == 0x7f || (byte < 0x20 && c != '\t' && c != '\n' && c != '\f' && c != '\r')) return false;
    }
    return true;
}

bool isEditableGistFile(const QString &path) {
    const QFileInfo info(path);
    if (!info.isFile() || !isGistCandidate(info.fileName(), info.size())) return false;
    QFile file(path);
    return file.open(QIODevice::ReadOnly) && isEditableGistText(info.fileName(), file.readAll());
}

QString renamedGistFile(const QString &typed, const QString &ext) {
    QString name = typed.trimmed();
    if (name.isEmpty() || name.startsWith('.')) return {};
    for (const QChar c : name)
        if (c == '/' || c == ':' || c.category() == QChar::Other_Control || c.category() == QChar::Other_Format) return {};
    if (!ext.isEmpty() && extension(name).compare(ext, Qt::CaseInsensitive) != 0) name += "." + ext;
    return name.toUtf8().size() <= 255 ? name : QString();
}

bool precedes(const Row &a, const Row &b, bool byName, bool ascending) {
    if (byName) {
        const int order = QString::localeAwareCompare(a.name.toCaseFolded(), b.name.toCaseFolded());
        return ascending ? order < 0 : order > 0;
    }
    if (!a.date.isValid()) return false;
    if (!b.date.isValid()) return true;
    return ascending ? a.date < b.date : a.date > b.date;
}

} // namespace FileRules
