#include "vault.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStringDecoder>
#include <QTimeZone>
#include <QUuid>
#include <algorithm>

#include "filerules.h"
#include "notetext.h"

namespace {

constexpr auto visibleFolders = QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks;

QDateTime modified(const QString &path) {
    return QFileInfo(path).lastModified();
}

QDateTime born(const QString &path) {
    const QFileInfo info(path);
    return info.birthTime().isValid() ? info.birthTime() : info.lastModified();
}

QString parentOf(const QString &path) {
    const qsizetype slash = path.lastIndexOf('/');
    return slash < 0 ? QString() : path.left(slash);
}

QString nameOf(const QString &path) {
    return path.mid(path.lastIndexOf('/') + 1);
}

bool isMarkdownName(const QString &name) {
    return FileRules::extension(name) == "md" || FileRules::isEncryptedMarkdown(name);
}

QStringList knownTags(const QStringList &tags) {
    QStringList known;
    for (const QString &tag : tags)
        if (Vault::tagNames().contains(tag)) known << tag;
    return known;
}

QStringList parseTags(QString raw) {
    static const QRegularExpression edges("^[\\[\\]\\s\"']+|[\\[\\]\\s\"']+$");
    QStringList tags;
    for (QString tag : raw.remove(edges).split(',')) tags << tag.remove(edges).toLower();
    return knownTags(tags);
}

QDateTime parseDate(const QString &text) {
    return QDateTime::fromString(text, Qt::ISODate);
}

QString isoDate(const QDateTime &date) {
    return date.toUTC().toString("yyyy-MM-dd'T'HH:mm:ss'Z'");
}

QString normalId(const QString &id) {
    return QUuid::fromString(id).toString(QUuid::WithoutBraces).toUpper();
}

} // namespace

bool Note::isGist() const {
    return Vault::isGistFolder(folder);
}

bool Note::isPlainText() const {
    return isGist() && FileRules::extension(title).toLower() != "md";
}

QString Note::filename() const {
    const QString name = isGist() ? title : NoteText::sanitizeForFilename(title) + ".md";
    return encrypted ? name + ".age" : name;
}

Vault::Vault(const QString &root) : m_root(QDir::cleanPath(root)), m_sidecar(m_root) {}

const QStringList &Vault::tagNames() {
    static const QStringList names{"red", "orange", "yellow", "green", "blue", "purple", "gray"};
    return names;
}

bool Vault::isGistFolder(const QString &folder) {
    return folder == "Gists" || folder.startsWith("Gists/");
}

QString Vault::newId() {
    return QUuid::createUuid().toString(QUuid::WithoutBraces).toUpper();
}

bool Vault::fail(const QString &message) {
    m_error = message;
    return false;
}

void Vault::changed(const QString &path) {
    if (onActivity) onActivity(path);
}

bool Vault::saveSidecar() {
    QString why;
    return m_sidecar.save(&why) || fail(why);
}

bool Vault::open() {
    if (!QDir().mkpath(m_root + "/.edgemark") || !QDir().mkpath(trashRoot()))
        return fail(tr("The notes folder can't be created"));
    QString why;
    return m_sidecar.load(&why) || fail(why);
}

QStringList Vault::folders() const {
    QStringList found;
    QStringList pending{QString()};
    while (!pending.isEmpty()) {
        const QString parent = pending.takeFirst();
        for (const QString &name : QDir(absolute(parent)).entryList(visibleFolders, QDir::Name)) {
            const QString folder = parent.isEmpty() ? name : parent + "/" + name;
            found << folder;
            pending << folder;
        }
    }
    found.sort();
    return found;
}

bool Vault::writeFile(const QString &path, const QByteArray &data) {
    if (!QDir().mkpath(QFileInfo(path).path())) return fail(tr("The folder can't be created"));
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) return fail(file.errorString());
    return true;
}

bool Vault::writeBody(const Note &note, const QString &path) {
    if (!note.encrypted) return writeFile(path, note.content.toUtf8());
    if (note.locked) return true;
    const QString payload = FileRules::embedTags(note.tags, note.content);
    if (QFile current(path); crypto.unlocked() && crypto.decrypt && current.open(QIODevice::ReadOnly)) {
        QString why;
        if (crypto.decrypt(current.readAll(), &why) == payload) return true;
    }
    const auto sealed = crypto.encrypt ? crypto.encrypt(payload) : std::nullopt;
    if (!sealed) return fail(tr("Encryption isn't set up"));
    return writeFile(path, *sealed);
}

bool Vault::rename(const QString &from, const QString &to) {
    if (from == to) return true;
    if (QFileInfo::exists(to)) return fail(tr("%1 already exists").arg(nameOf(to)));
    if (!QDir().mkpath(QFileInfo(to).path()) || !QDir().rename(from, to))
        return fail(tr("%1 can't be moved").arg(nameOf(from)));
    return true;
}

void Vault::mergeFolder(const QString &from, const QString &to) {
    if (!QFileInfo(from).isDir() || from == to) return;
    if (!QFileInfo::exists(to)) {
        rename(from, to);
        return;
    }
    for (const QString &name : QDir(from).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot))
        rename(from + "/" + name, to + "/" + name);
    QDir().rmdir(from);
}

bool Vault::relinkImages(Note &note, const QStringList &oldStems, const QString &newStem) {
    const QString before = note.content;
    const QStringList images = QDir(assetFolder(newStem, note.folder)).entryList(QDir::Files | QDir::Hidden);
    for (const QString &oldStem : oldStems)
        for (const QString &image : images) note.content.replace("(." + oldStem + "/" + image + ")", "(." + newStem + "/" + image + ")");
    return note.content != before;
}

QString Vault::assetFolder(const QString &stem, const QString &folder, bool inTrash) const {
    if (inTrash) return trashRoot() + "/." + stem;
    return absolute(folder.isEmpty() ? "." + stem : folder + "/." + stem);
}

QStringList Vault::assetFolders(const Note &note) const {
    const QString stem = FileRules::stem(note.diskName());
    QStringList stems{NoteText::safeAssetStem(stem), stem};
    stems.removeDuplicates();
    return stems;
}

std::optional<QString> Vault::readText(const QString &path, const QString &folder) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return std::nullopt;
    const QByteArray data = file.readAll();
    if (isGistFolder(folder)) {
        if (const auto text = FileRules::decodeUtf8(data)) return text;
        if (FileRules::extension(path) != "md") return std::nullopt;
    }
    return NoteText::decode(data);
}

Note Vault::makeNote(const QString &path, const QString &folder, const QString &text) {
    const bool inTrash = path.startsWith(trashRoot() + "/");
    const bool inGist = !inTrash && isGistFolder(folder);
    const QString relative = path.mid((inTrash ? trashRoot() : m_root).size() + 1);

    Note note;
    note.folder = folder;
    note.savedFilename = nameOf(path);
    note.encrypted = FileRules::isEncrypted(note.savedFilename);

    if (const QString id = inTrash ? m_sidecar.trashIdForFilename(relative) : QString(); !id.isEmpty()) {
        const Sidecar::Trash entry = m_sidecar.trash.value(id);
        note.id = id;
        note.folder = parentOf(entry.originalPath);
        note.content = note.isGist() ? text : NoteText::strippingLegacyFrontMatter(text);
        note.title = note.isGist() ? nameOf(entry.originalPath) : NoteText::title(note.content);
        note.createdAt = entry.createdAt;
        note.modifiedAt = note.savedAt = entry.modifiedAt;
        note.trashedAt = entry.trashedAt;
        note.tags = knownTags(entry.tags);
        return note;
    }
    if (const QString id = inTrash ? QString() : m_sidecar.noteIdForPath(relative); !id.isEmpty()) {
        const Sidecar::Note entry = m_sidecar.notes.value(id);
        note.id = id;
        note.content = inGist ? text : NoteText::strippingLegacyFrontMatter(text);
        note.title = inGist ? note.savedFilename : NoteText::title(note.content);
        note.createdAt = entry.createdAt;
        note.modifiedAt = inGist ? modified(path) : entry.modifiedAt;
        note.savedAt = modified(path);
        note.tags = knownTags(entry.tags);
        return note;
    }

    const auto legacy = inGist ? std::nullopt : NoteText::legacyFrontMatter(text);
    note.content = legacy ? legacy->body : text;
    note.title = inGist ? note.savedFilename : NoteText::title(note.content);
    note.createdAt = born(path);
    note.modifiedAt = modified(path);
    if (legacy) {
        const auto &meta = legacy->metadata;
        note.id = normalId(meta.value("id"));
        if (meta.contains("title")) note.title = meta.value("title");
        if (const auto date = parseDate(meta.value("created")); date.isValid()) note.createdAt = date;
        if (const auto date = parseDate(meta.value("modified")); date.isValid()) note.modifiedAt = date;
        if (inTrash) note.folder = meta.value("folder", folder);
        note.trashedAt = parseDate(meta.value("trashed"));
        note.tags = parseTags(meta.value("tags"));
    } else {
        note.id = newId();
    }
    note.savedAt = modified(path);
    if (inTrash) {
        if (!note.trashedAt.isValid()) note.trashedAt = note.modifiedAt;
        const QString name = legacy ? note.title + ".md" : note.savedFilename;
        m_sidecar.trash.insert(note.id, {relative, note.folder.isEmpty() ? name : note.folder + "/" + name, note.trashedAt,
                                         note.createdAt, note.modifiedAt, note.encrypted ? QStringList() : note.tags, {}});
    } else {
        m_sidecar.notes.insert(note.id, {relative, note.createdAt, note.modifiedAt, note.savedAt,
                                         note.encrypted ? QStringList() : note.tags, {}});
    }
    return note;
}

std::optional<Note> Vault::readNote(const QString &path, const QString &folder) {
    if (!FileRules::isEncrypted(path)) {
        const auto text = readText(path, folder);
        return text ? std::optional(makeNote(path, folder, *text)) : std::nullopt;
    }
    Note note = makeNote(path, folder, {});
    note.locked = true;
    note.tags.clear();
    note.title = note.isGist() ? FileRules::plainName(note.title)
                               : FileRules::lockedTitle(note.savedFilename, path.startsWith(trashRoot() + "/"));
    return unlock(note);
}

Note Vault::unlock(Note note) {
    if (!note.encrypted || !crypto.unlocked() || !crypto.decrypt) return note;
    const QString path = note.trashedAt.isValid() ? trashRoot() + "/" + note.savedFilename : absolute(note.diskPath());
    QFile file(path);
    note.locked = true;
    note.lockError = "unreadable";
    if (!file.open(QIODevice::ReadOnly)) return note;
    const auto payload = crypto.decrypt(file.readAll(), &note.lockError);
    if (!payload) return note;
    const auto parts = FileRules::extractTags(*payload);
    note.locked = false;
    note.lockError.clear();
    note.content = note.isGist() ? parts.text : NoteText::strippingLegacyFrontMatter(parts.text);
    note.tags = knownTags(parts.tags);
    if (!note.isGist()) note.title = NoteText::title(note.content);
    note.savedAt = modified(path);
    return note;
}

void Vault::loadFolder(const QString &folder, QList<Note> &notes) {
    const QDir directory(absolute(folder));
    for (const QString &name : directory.entryList(QDir::Files, QDir::Name)) {
        const QString path = QDir::cleanPath(directory.filePath(name));
        const bool gistFile = isGistFolder(folder) && (FileRules::isEncrypted(name) || FileRules::isEditableGistFile(path));
        if (!isMarkdownName(name) && !gistFile) continue;
        if (const auto note = readNote(path, folder)) notes << *note;
    }
}

QList<Note> Vault::loadNotes() {
    const auto before = m_sidecar.notes.size();
    QList<Note> notes;
    loadFolder({}, notes);
    for (const QString &folder : folders()) loadFolder(folder, notes);
    resolveDuplicates(notes);
    if (m_sidecar.notes.size() != before) saveSidecar();
    return notes;
}

void Vault::resolveDuplicates(QList<Note> &notes) {
    QMap<QString, QList<qsizetype>> groups;
    QSet<QString> taken;
    auto key = [](const Note &note) { return note.folder + "/" + NoteText::sanitizeForFilename(note.title).toLower(); };
    for (qsizetype i = 0; i < notes.size(); ++i) {
        taken << key(notes[i]);
        if (!notes[i].isGist() && !notes[i].encrypted) groups[key(notes[i])] << i;
    }
    for (QList<qsizetype> group : groups) {
        if (group.size() < 2) continue;
        std::stable_sort(group.begin(), group.end(), [&](auto a, auto b) { return notes[a].createdAt < notes[b].createdAt; });
        for (qsizetype n = 1; n < group.size(); ++n) {
            Note &note = notes[group[n]];
            const QString base = note.title;
            for (int counter = 2; n && taken.contains(key(note)); ++counter) note.title = base + " " + QString::number(counter);
            taken << key(note);
            note.content = NoteText::withTitle(note.content, note.title);
            write(note);
        }
    }
}

QDateTime Vault::modifiedOnDisk(const Note &note) const {
    return modified(absolute(note.diskPath()));
}

bool Vault::changedOutside(const Note &note) const {
    const QDateTime at = modifiedOnDisk(note);
    return !note.savedFilename.isEmpty() && at.isValid() && at != note.savedAt;
}

bool Vault::catchUp(Note &note) {
    if (note.locked || !changedOutside(note)) return true;
    const auto fresh = reload(note);
    if (!fresh) return fail(tr("The notes can't be read"));
    note = *fresh;
    return true;
}

std::optional<Note> Vault::reload(const Note &note) {
    if (note.encrypted) {
        const Note fresh = unlock(note);
        if (note.locked || fresh.locked) return std::nullopt;
        Note result = fresh;
        result.modifiedAt = fresh.savedAt;
        return result;
    }
    const QString path = absolute(note.diskPath());
    const auto text = readText(path, note.folder);
    if (!text) return std::nullopt;
    Note result = note;
    result.content = note.isGist() ? *text : NoteText::strippingLegacyFrontMatter(*text);
    if (!note.isGist()) result.title = NoteText::title(result.content);
    result.modifiedAt = result.savedAt = modified(path);
    record(result);
    saveSidecar();
    return result;
}

void Vault::record(const Note &note) {
    Sidecar::Note &entry = m_sidecar.notes[note.id];
    entry.path = note.diskPath();
    entry.createdAt = note.createdAt;
    entry.modifiedAt = note.modifiedAt;
    entry.savedAt = note.savedAt;
    entry.tags = note.encrypted ? QStringList() : note.tags;
}

bool Vault::write(Note &note) {
    if (note.locked) return true;
    const QString oldName = note.savedFilename;
    QString name = note.isGist() ? note.diskName() : note.filename();
    auto pathFor = [&](const QString &file) { return absolute(note.folder.isEmpty() ? file : note.folder + "/" + file); };

    if (oldName.isEmpty()) {
        if (QFileInfo::exists(pathFor(name))) return fail(tr("%1 already exists").arg(name));
    } else if (oldName != name) {
        if (QFileInfo::exists(pathFor(name))) {
            name = oldName;
        } else {
            if (QFileInfo::exists(pathFor(oldName)) && !rename(pathFor(oldName), pathFor(name))) return false;
            const QStringList oldStems = assetFolders(note);
            const QString newStem = NoteText::safeAssetStem(FileRules::stem(name));
            for (const QString &oldStem : oldStems) {
                const QString from = assetFolder(oldStem, note.folder), to = assetFolder(newStem, note.folder);
                if (oldStem == newStem || !QFileInfo(from).isDir()) continue;
                mergeFolder(from, to);
            }
            relinkImages(note, oldStems, newStem);
        }
    }
    note.savedFilename = name;
    if (!writeBody(note, pathFor(name))) return false;
    note.savedAt = modified(pathFor(name));
    record(note);
    changed(pathFor(name));
    return saveSidecar();
}

bool Vault::remove(const Note &note) {
    const QString path = absolute(note.diskPath());
    if (!QFile::remove(path)) return fail(tr("%1 can't be deleted").arg(note.diskName()));
    m_sidecar.notes.remove(note.id);
    changed(path);
    return saveSidecar();
}

bool Vault::move(Note &note, const QString &folder, const QString &filename) {
    if (!catchUp(note)) return false;
    const QString name = filename.isEmpty() ? note.diskName() : filename;
    const QString from = absolute(note.diskPath()), to = absolute(folder.isEmpty() ? name : folder + "/" + name);
    if (!rename(from, to)) return false;
    const QString newStem = NoteText::safeAssetStem(FileRules::stem(name));
    const QStringList oldStems = assetFolders(note);
    for (const QString &stem : oldStems) mergeFolder(assetFolder(stem, note.folder), assetFolder(newStem, folder));
    note.folder = folder;
    note.savedFilename = name;
    if (relinkImages(note, oldStems, newStem) && !writeBody(note, to)) return false;
    note.savedAt = modified(to);
    record(note);
    changed(from);
    changed(to);
    return saveSidecar();
}

bool Vault::renameGistFile(Note &note, const QString &filename) {
    if (!catchUp(note)) return false;
    const QString to = absolute(note.folder + "/" + filename);
    if (!rename(absolute(note.diskPath()), to)) return false;
    note.savedFilename = filename;
    note.title = FileRules::plainName(filename);
    note.savedAt = modified(to);
    record(note);
    changed(to);
    return saveSidecar();
}

bool Vault::trash(Note &note) {
    if (!catchUp(note)) return false;
    const QString original = note.diskPath(), from = absolute(original);
    QString name = note.id + "_" + NoteText::sanitizeForFilename(note.title, 211) + ".md";
    if (note.encrypted) name += ".age";
    const QString to = trashRoot() + "/" + name;
    if (!writeBody(note, from) || !rename(from, to)) return false;

    const QString trashStem = FileRules::stem(name);
    QStringList stems = assetFolders(note);
    if (const QString titled = NoteText::sanitizeForFilename(note.title); !stems.contains(titled)) stems << titled;
    for (const QString &stem : stems) mergeFolder(assetFolder(stem, note.folder), assetFolder(trashStem, {}, true));

    if (!note.trashedAt.isValid()) note.trashedAt = QDateTime::currentDateTimeUtc();
    note.savedFilename = name;
    m_sidecar.notes.remove(note.id);
    m_sidecar.trash.insert(note.id, {name, original, note.trashedAt, note.createdAt, note.modifiedAt,
                                     note.encrypted ? QStringList() : note.tags, {}});
    changed(from);
    return saveSidecar();
}

QString Vault::unusedName(const QString &name, const QString &folder) const {
    const QString plain = FileRules::plainName(name), stem = FileRules::withoutExtension(plain);
    const QString tail = name.mid(stem.size());
    QString candidate = name;
    for (int counter = 2; QFileInfo::exists(absolute(folder.isEmpty() ? candidate : folder + "/" + candidate)); ++counter)
        candidate = stem + " " + QString::number(counter) + tail;
    return candidate;
}

bool Vault::restore(Note &note) {
    const QString trashed = note.savedFilename, from = trashRoot() + "/" + trashed;
    Note restored = note;
    restored.savedFilename.clear();
    restored.trashedAt = {};
    restored.savedFilename = unusedName(restored.filename(), restored.folder);
    const QString to = absolute(restored.diskPath());
    if (!rename(from, to)) return false;
    const QString newStem = assetFolders(restored).first();
    mergeFolder(assetFolder(FileRules::stem(trashed), {}, true), assetFolder(newStem, restored.folder));
    const QString oldStem = FileRules::stem(nameOf(m_sidecar.trash.value(note.id).originalPath));
    if (relinkImages(restored, {NoteText::safeAssetStem(oldStem), oldStem}, newStem) && !writeBody(restored, to)) return false;
    restored.savedAt = modified(to);
    m_sidecar.trash.remove(note.id);
    record(restored);
    note = restored;
    changed(to);
    return saveSidecar();
}

bool Vault::removeTrashed(const Note &note) {
    if (note.savedFilename.isEmpty() || !QFile::remove(trashRoot() + "/" + note.savedFilename))
        return fail(tr("%1 can't be deleted").arg(note.title));
    const QString images = assetFolder(FileRules::stem(note.savedFilename), {}, true);
    if (QFileInfo(images).isDir()) QDir(images).removeRecursively();
    m_sidecar.trash.remove(note.id);
    return saveSidecar();
}

bool Vault::seal(Note &note) {
    if (note.encrypted || !crypto.unlocked()) return fail(tr("Encryption isn't set up"));
    if (!catchUp(note)) return false;
    const QString from = absolute(note.diskPath()), to = from + ".age";
    if (QFileInfo::exists(to)) return fail(tr("%1 already exists").arg(nameOf(to)));
    Note sealed = note;
    sealed.encrypted = true;
    sealed.savedFilename = note.diskName() + ".age";
    if (!writeBody(sealed, to)) return false;
    const Note check = unlock(sealed);
    if (check.locked || check.content != note.content || check.tags != note.tags) {
        QFile::remove(to);
        return fail(tr("The encrypted note didn't open again, so the original was kept"));
    }
    if (!QFile::remove(from)) {
        QFile::remove(to);
        return fail(tr("%1 can't be deleted").arg(note.diskName()));
    }
    sealed.savedAt = modified(to);
    note = sealed;
    record(note);
    changed(to);
    return saveSidecar();
}

bool Vault::unseal(Note &note) {
    if (!note.encrypted || note.locked) return fail(tr("The note is locked"));
    if (!catchUp(note)) return false;
    const QString from = absolute(note.diskPath()), to = FileRules::plainName(from);
    if (QFileInfo::exists(to)) return fail(tr("%1 already exists").arg(nameOf(to)));
    if (!writeFile(to, note.content.toUtf8())) return false;
    QFile::remove(from);
    note.savedFilename = nameOf(to);
    note.encrypted = false;
    note.savedAt = modified(to);
    record(note);
    changed(to);
    return saveSidecar();
}

bool Vault::createFolder(const QString &folder) {
    return QDir().mkpath(absolute(folder)) || fail(tr("The folder can't be created"));
}

bool Vault::renameFolder(const QString &from, const QString &to) {
    if (from.isEmpty() || to.isEmpty() || !rename(absolute(from), absolute(to))) return false;
    for (Sidecar::Note &entry : m_sidecar.notes)
        if (entry.path.startsWith(from + "/")) entry.path = to + entry.path.mid(from.size());
    m_sidecar.renameFolder(from, to);
    changed(absolute(to));
    return saveSidecar();
}

bool Vault::trashFolder(const QString &folder) {
    if (folder.isEmpty()) return false;
    const QDateTime now = QDateTime::currentDateTimeUtc();
    const QString directory = newId() + "_" + nameOf(folder);
    if (!rename(absolute(folder), trashRoot() + "/" + directory)) return false;
    const QString prefix = folder + "/";
    for (const QString &id : m_sidecar.notes.keys()) {
        const Sidecar::Note entry = m_sidecar.notes.value(id);
        if (!entry.path.startsWith(prefix)) continue;
        m_sidecar.notes.remove(id);
        m_sidecar.trash.insert(id, {directory + "/" + entry.path.mid(prefix.size()), entry.path, now, entry.createdAt,
                                    entry.modifiedAt, entry.tags, entry.extra});
    }
    changed(absolute(folder));
    const QString meta = "---\ntrashedAt: " + isoDate(now) + "\noriginalPath: " + folder + "\n---";
    return writeFile(trashRoot() + "/" + directory + "/.folder.md", meta.toUtf8()) && saveSidecar();
}

bool Vault::restoreFolder(const TrashedFolder &folder) {
    const QString from = trashRoot() + "/" + folder.directory, to = absolute(folder.originalPath);
    if (!rename(from, to)) return false;
    QFile::remove(to + "/.folder.md");
    for (const QString &id : m_sidecar.trash.keys()) {
        const Sidecar::Trash entry = m_sidecar.trash.value(id);
        if (!entry.filename.startsWith(folder.directory + "/")) continue;
        m_sidecar.trash.remove(id);
        const QDateTime saved = modified(absolute(entry.originalPath));
        m_sidecar.notes.insert(id, {entry.originalPath, entry.createdAt, entry.modifiedAt,
                                    saved.isValid() ? saved : entry.modifiedAt, entry.tags, entry.extra});
    }
    changed(to);
    return saveSidecar();
}

bool Vault::removeTrashedFolder(const TrashedFolder &folder) {
    if (folder.directory.isEmpty() || !QDir(trashRoot() + "/" + folder.directory).removeRecursively())
        return fail(tr("%1 can't be deleted").arg(folder.name));
    m_sidecar.trash.removeIf([&](const auto &it) { return it.value().filename.startsWith(folder.directory + "/"); });
    return saveSidecar();
}

QList<Note> Vault::loadTrashedNotes() {
    const auto before = m_sidecar.trash.size();
    QList<Note> notes;
    for (const QString &name : QDir(trashRoot()).entryList(QDir::Files, QDir::Name))
        if (isMarkdownName(name))
            if (const auto note = readNote(trashRoot() + "/" + name, {})) notes << *note;
    if (m_sidecar.trash.size() != before) saveSidecar();
    return notes;
}

void Vault::loadTree(const QString &directory, const QString &folder, QList<Note> &notes) {
    for (const QString &name : QDir(directory).entryList(QDir::Files, QDir::Name))
        if (isMarkdownName(name))
            if (const auto note = readNote(directory + "/" + name, folder)) notes << *note;
    for (const QString &name : QDir(directory).entryList(visibleFolders, QDir::Name))
        loadTree(directory + "/" + name, folder + "/" + name, notes);
}

QList<TrashedFolder> Vault::loadTrashedFolders() {
    QList<TrashedFolder> found;
    for (const QString &directory : QDir(trashRoot()).entryList(visibleFolders | QDir::Hidden, QDir::Name)) {
        QFile file(trashRoot() + "/" + directory + "/.folder.md");
        if (!file.open(QIODevice::ReadOnly)) continue;
        const auto meta = NoteText::frontMatter(QString::fromUtf8(file.readAll()));
        if (!meta) continue;
        TrashedFolder folder;
        folder.trashedAt = parseDate(meta->metadata.value("trashedAt"));
        folder.originalPath = meta->metadata.value("originalPath");
        if (!folder.trashedAt.isValid() || folder.originalPath.isEmpty()) continue;
        folder.directory = directory;
        folder.id = directory.section('_', 0, 0);
        folder.name = nameOf(folder.originalPath);
        loadTree(trashRoot() + "/" + directory, folder.originalPath, folder.notes);
        found << folder;
    }
    return found;
}

std::optional<QString> Vault::saveImage(const QByteArray &data, const QString &extension, const Note &note) {
    const QString stem = assetFolders(note).first(), name = "IMG-" + newId() + "." + extension;
    if (!writeFile(assetFolder(stem, note.folder) + "/" + name, data)) return std::nullopt;
    return "![](." + stem + "/" + name + ")";
}

void Vault::cleanImages(const Note &note, const QStringList &otherBodies) {
    if (note.locked) return;
    for (const QString &stem : assetFolders(note)) {
        QDir directory(assetFolder(stem, note.folder));
        if (!directory.exists()) continue;
        for (const QString &name : FileRules::orphanedImages(directory.entryList(QDir::Files | QDir::Hidden), note.content, otherBodies))
            directory.remove(name);
        QDir().rmdir(directory.path());
    }
}
