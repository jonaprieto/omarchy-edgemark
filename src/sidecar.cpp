#include "sidecar.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QTimeZone>
#include <optional>

namespace {

QString dateText(const QDateTime &date) {
    return date.toUTC().toString("yyyy-MM-dd'T'HH:mm:ss'Z'");
}

class Fields {
public:
    explicit Fields(const QJsonValue &value) : m_rest(value.toObject()), m_ok(value.isObject()) {}
    QString text(const QString &key) {
        const QJsonValue value = m_rest.take(key);
        m_ok = m_ok && value.isString();
        return value.toString();
    }
    QDateTime date(const QString &key) {
        const QDateTime value = QDateTime::fromString(text(key), Qt::ISODate);
        m_ok = m_ok && value.isValid();
        return value;
    }
    QStringList list(const QString &key) {
        const QJsonValue value = m_rest.take(key);
        m_ok = m_ok && value.isArray();
        QStringList list;
        for (const QJsonValue &item : value.toArray()) list << item.toString();
        return list;
    }
    QJsonObject rest() const { return m_rest; }
    bool ok() const { return m_ok; }

private:
    QJsonObject m_rest;
    bool m_ok;
};

QByteArray quoted(const QString &text) {
    QByteArray out = "\"";
    for (const char c : text.toUtf8()) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '/': out += "\\/"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (uchar(c) < 0x20) out += "\\u" + QByteArray::number(uchar(c), 16).rightJustified(4, '0');
            else out += c;
        }
    }
    return out + '"';
}

void write(QByteArray &out, const QJsonValue &value, int depth) {
    const QByteArray outer(depth * 2, ' '), inner(depth * 2 + 2, ' ');
    if (value.isObject()) {
        const QJsonObject object = value.toObject();
        out += "{\n";
        for (auto it = object.begin(); it != object.end(); ++it) {
            if (it != object.begin()) out += ",\n";
            out += inner + quoted(it.key()) + " : ";
            write(out, it.value(), depth + 1);
        }
        out += "\n" + outer + "}";
    } else if (value.isArray()) {
        const QJsonArray array = value.toArray();
        out += "[\n";
        for (qsizetype i = 0; i < array.size(); ++i) {
            if (i) out += ",\n";
            out += inner;
            write(out, array[i], depth + 1);
        }
        out += "\n" + outer + "]";
    } else if (value.isString()) {
        out += quoted(value.toString());
    } else {
        const QByteArray wrapped = QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact);
        out += wrapped.mid(1, wrapped.size() - 2);
    }
}

QJsonValue mergedValue(const QJsonValue &base, const QJsonValue &ours, const QJsonValue &theirs, int depth) {
    if (ours == theirs || theirs == base) return ours;
    if (ours == base || ours.isUndefined()) return theirs;
    if (theirs.isUndefined() || !ours.isObject() || !theirs.isObject()) return ours;
    const QJsonObject a = ours.toObject(), b = theirs.toObject(), before = base.toObject();
    if (depth == 2) return b.value("modifiedAt").toString() > a.value("modifiedAt").toString() ? theirs : ours;
    QJsonObject result;
    for (const QString &key : a.keys() + b.keys())
        if (const QJsonValue value = mergedValue(before.value(key), a.value(key), b.value(key), depth + 1); !value.isUndefined()) result[key] = value;
    return result;
}

} // namespace

QJsonObject Sidecar::merged(const QJsonObject &base, const QJsonObject &ours, const QJsonObject &theirs) {
    return mergedValue(base, ours, theirs, 0).toObject();
}

bool Sidecar::exists() const {
    return QFile::exists(path());
}

bool Sidecar::load(QString *error) {
    m_seen.clear();
    if (!exists()) {
        m_unreadable = false;
        return true;
    }
    m_unreadable = true;
    auto fail = [&](const QString &why) {
        if (error) *error = why;
        return false;
    };
    QFile file(path());
    if (!file.open(QIODevice::ReadOnly)) return fail(file.errorString());
    QJsonParseError parse;
    const QByteArray data = file.readAll();
    const QJsonDocument document = QJsonDocument::fromJson(data, &parse);
    if (!document.isObject()) return fail(parse.errorString());
    if (!apply(document.object(), error)) return false;
    m_seen = data;
    m_unreadable = false;
    return true;
}

bool Sidecar::apply(const QJsonObject &document, QString *error) {
    auto fail = [&](const QString &why) {
        if (error) *error = why;
        return false;
    };
    QJsonObject rest = document;
    QMap<QString, Note> loadedNotes;
    QMap<QString, Trash> loadedTrash;
    QMap<QString, QString> loadedColors;
    const QJsonObject noteObjects = rest.take("notes").toObject();
    for (auto it = noteObjects.begin(); it != noteObjects.end(); ++it) {
        Fields fields(it.value());
        Note note{fields.text("path"), fields.date("createdAt"), fields.date("modifiedAt"), fields.date("savedAt"),
                  fields.list("tags"), {}};
        if (!fields.ok()) return fail(it.key());
        note.extra = fields.rest();
        loadedNotes.insert(it.key(), note);
    }
    const QJsonObject trashObjects = rest.take("trash").toObject();
    for (auto it = trashObjects.begin(); it != trashObjects.end(); ++it) {
        Fields fields(it.value());
        Trash entry{fields.text("filename"), fields.text("originalPath"), fields.date("trashedAt"),
                    fields.date("createdAt"), fields.date("modifiedAt"), fields.list("tags"), {}};
        if (!fields.ok()) return fail(it.key());
        entry.extra = fields.rest();
        loadedTrash.insert(it.key(), entry);
    }
    const QJsonObject folderObjects = rest.take("folders").toObject();
    for (auto it = folderObjects.begin(); it != folderObjects.end(); ++it)
        loadedColors.insert(it.key(), it.value().toObject().value("color").toString());

    notes = loadedNotes;
    trash = loadedTrash;
    folderColors = loadedColors;
    m_extra = rest;
    return true;
}

bool Sidecar::save(QString *error) {
    auto fail = [&](const QString &why) {
        if (error) *error = why;
        return false;
    };
    if (m_unreadable)
        return fail(tr("The notes' metadata file can't be read, so it was left alone"));

    QJsonObject noteObjects, trashObjects, folderObjects;
    for (auto it = notes.cbegin(); it != notes.cend(); ++it) {
        QJsonObject entry = it->extra;
        entry["path"] = it->path;
        entry["createdAt"] = dateText(it->createdAt);
        entry["modifiedAt"] = dateText(it->modifiedAt);
        entry["savedAt"] = dateText(it->savedAt);
        entry["tags"] = QJsonArray::fromStringList(it->tags);
        noteObjects[it.key()] = entry;
    }
    for (auto it = trash.cbegin(); it != trash.cend(); ++it) {
        QJsonObject entry = it->extra;
        entry["filename"] = it->filename;
        entry["originalPath"] = it->originalPath;
        entry["trashedAt"] = dateText(it->trashedAt);
        entry["createdAt"] = dateText(it->createdAt);
        entry["modifiedAt"] = dateText(it->modifiedAt);
        entry["tags"] = QJsonArray::fromStringList(it->tags);
        trashObjects[it.key()] = entry;
    }
    for (auto it = folderColors.cbegin(); it != folderColors.cend(); ++it)
        folderObjects[it.key()] = QJsonObject{{"color", it.value()}};

    QJsonObject object = m_extra;
    if (!object.contains("version")) object["version"] = 2;
    object["notes"] = noteObjects;
    object["trash"] = trashObjects;
    object["folders"] = folderObjects;

    if (QFile current(path()); current.open(QIODevice::ReadOnly)) {
        const QByteArray disk = current.readAll();
        if (disk != m_seen) {
            const QJsonDocument theirs = QJsonDocument::fromJson(disk);
            if (!theirs.isObject()) return fail(tr("The notes' metadata file can't be read, so it was left alone"));
            object = merged(QJsonDocument::fromJson(m_seen).object(), object, theirs.object());
            if (!apply(object, error)) return false;
        }
    }

    QDir().mkpath(m_root + "/.edgemark");
    QSaveFile file(path());
    file.setDirectWriteFallback(false);
    const QByteArray data = encode(object);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        return fail(file.errorString());
    m_seen = data;
    return true;
}

QString Sidecar::noteIdForPath(const QString &path) const {
    for (auto it = notes.cbegin(); it != notes.cend(); ++it)
        if (it->path == path) return it.key();
    return {};
}

QString Sidecar::trashIdForFilename(const QString &filename) const {
    for (auto it = trash.cbegin(); it != trash.cend(); ++it)
        if (it->filename == filename) return it.key();
    return {};
}

void Sidecar::renameFolder(const QString &from, const QString &to) {
    if (from == to) return;
    QMap<QString, QString> renamed;
    for (auto it = folderColors.cbegin(); it != folderColors.cend(); ++it) {
        const bool inside = it.key() == from || it.key().startsWith(from + "/");
        renamed.insert(inside ? to + it.key().mid(from.size()) : it.key(), it.value());
    }
    folderColors = renamed;
}

void Sidecar::removeFolder(const QString &path) {
    folderColors.removeIf([&](const auto &it) { return it.key() == path || it.key().startsWith(path + "/"); });
}

QByteArray Sidecar::encode(const QJsonObject &object) {
    QByteArray out;
    write(out, object, 0);
    return out;
}
