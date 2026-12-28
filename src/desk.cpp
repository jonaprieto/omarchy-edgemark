// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#include "desk.h"

#include <QBuffer>
#include <QClipboard>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDesktopServices>
#include <QDir>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QImage>
#include <QMimeData>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTextDocument>

#include "filerules.h"

namespace {

const QStringList imageTypes{"png", "jpg", "jpeg", "gif", "webp", "svg", "bmp", "tiff", "heic"};

QString documents() {
    return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
}

} // namespace

Desk::Desk(Store *store, Settings *settings, Renderer *renderer, FilePicker *picker, const QString &autostartFile, QObject *parent)
    : QObject(parent), m_store(store), m_settings(settings), m_renderer(renderer), m_picker(picker),
      m_autostart(autostartFile.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/autostart/edgemark.desktop" : autostartFile) {
    connect(m_picker, &FilePicker::failed, this, [this](const QString &message) { emit m_store->toast(message, true); });
    connect(m_store, &Store::reminderDue, this, &Desk::notify);
}

bool Desk::autostart() const {
    return QFile::exists(m_autostart);
}

void Desk::setAutostart(bool on) {
    if (on == autostart()) return;
    if (on) {
        QDir().mkpath(QFileInfo(m_autostart).path());
        QSaveFile file(m_autostart);
        const QByteArray entry = "[Desktop Entry]\nType=Application\nName=EdgeMark\nExec=edgemark start\nIcon=edgemark\nNoDisplay=true\n";
        if (!file.open(QIODevice::WriteOnly) || file.write(entry) != entry.size() || !file.commit()) emit m_store->toast(file.errorString(), true);
    } else {
        QFile::remove(m_autostart);
    }
    emit autostartChanged();
}

QStringList Desk::families() const {
    return QFontDatabase::families();
}

QStringList Desk::monoFamilies() const {
    QStringList list = QFontDatabase::families();
    list.removeIf([](const QString &family) { return !QFontDatabase::isFixedPitch(family); });
    return list;
}

void Desk::copy(const QString &text) {
    QGuiApplication::clipboard()->setText(text);
}

void Desk::copyRich(const QString &markdown) {
    QTextDocument document;
    document.setMarkdown(markdown);
    auto *data = new QMimeData;
    data->setHtml(document.toHtml());
    data->setText(m_store->plainText(markdown));
    QGuiApplication::clipboard()->setMimeData(data);
}

QString Desk::clipboardText() const {
    return QGuiApplication::clipboard()->text();
}

void Desk::open(const QString &target, const QString &folder) {
    const QUrl url(target);
    static const QStringList allowed{"http", "https", "mailto"};
    if (allowed.contains(url.scheme().toLower())) QDesktopServices::openUrl(url);
    else if (url.isRelative() && !folder.isEmpty()) reveal(QDir(folder).absoluteFilePath(QUrl::fromPercentEncoding(target.toUtf8())));
    else emit m_store->toast(tr("EdgeMark opens only web and mail links"), true);
}

void Desk::reveal(const QString &path) {
    if (!QFileInfo::exists(path)) return emit m_store->toast(tr("%1 isn't there").arg(QFileInfo(path).fileName()), true);
    QDBusMessage call = QDBusMessage::createMethodCall("org.freedesktop.FileManager1", "/org/freedesktop/FileManager1", "org.freedesktop.FileManager1", "ShowItems");
    call << QStringList{QUrl::fromLocalFile(path).toString()} << QString();
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [path, watcher] {
        if (watcher->isError()) QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).isDir() ? path : QFileInfo(path).path()));
        watcher->deleteLater();
    });
}

QStringList Desk::pastedImages() {
    const QMimeData *data = QGuiApplication::clipboard()->mimeData();
    if (!data) return {};
    if (data->hasUrls())
        if (const QStringList images = droppedImages(data->urls()); !images.isEmpty()) return images;
    if (!data->hasImage() || data->hasText()) return {};
    QByteArray png;
    QBuffer buffer(&png);
    if (!buffer.open(QIODevice::WriteOnly) || !data->imageData().value<QImage>().save(&buffer, "PNG")) return {};
    const QString image = m_store->saveImage(png, "png");
    return image.isEmpty() ? QStringList() : QStringList{image};
}

// Wayland can advertise a file transfer without yielding any local URLs.
QStringList Desk::droppedPng(const QByteArray &png) {
    if (png.size() > 64 * 1024 * 1024 || !png.startsWith(QByteArray::fromHex("89504e470d0a1a0a"))) return {};
    const QString link = m_store->saveImage(png, "png");
    return link.isEmpty() ? QStringList{} : QStringList{link};
}

QStringList Desk::droppedImages(const QList<QUrl> &urls) {
    QStringList images;
    for (const QUrl &url : urls) {
        const QString extension = FileRules::extension(url.fileName()).toLower();
        QFile file(url.toLocalFile());
        if (!url.isLocalFile() || !imageTypes.contains(extension) || !file.open(QIODevice::ReadOnly)) continue;
        if (const QString image = m_store->saveImage(file.readAll(), extension); !image.isEmpty()) images << image;
    }
    return images;
}

const Note *Desk::find(const QString &id) const {
    for (const Note &note : m_store->notes())
        if (note.id == id) return &note;
    return nullptr;
}

bool Desk::hasImages(const QString &id) const {
    const Note *note = find(id);
    if (!note) return false;
    static const QRegularExpression image("!\\[[^\\]]*\\]\\((?!https?:|data:)");
    return note->content.contains(image);
}

QString Desk::writeMarkdown(const Note &note, const QString &target) {
    static const QRegularExpression image("(!\\[[^\\]]*\\]\\()<?([^)>\\s]+)>?((?:\\s+\"[^\"]*\")?\\))");
    const QString folder = m_store->vault().root() + "/" + note.folder, name = FileRules::withoutExtension(QFileInfo(target).fileName()) + "-images";
    QHash<QString, QString> copied;
    QString text, rest = note.content;
    qsizetype from = 0;
    for (auto it = image.globalMatch(rest); it.hasNext();) {
        const auto match = it.next();
        const QString path = QUrl::fromPercentEncoding(match.captured(2).toUtf8()), source = QDir::cleanPath(folder + "/" + path);
        text += rest.mid(from, match.capturedStart() - from);
        from = match.capturedEnd();
        const bool ours = !path.contains(':') && QDir::isRelativePath(path) && source.startsWith(QDir::cleanPath(m_store->vault().root()) + "/") && QFileInfo(source).isFile();
        if (!ours) {
            text += match.captured();
            continue;
        }
        if (!copied.contains(source)) {
            const QString directory = QFileInfo(target).path() + "/" + name;
            if (!QDir().mkpath(directory)) return tr("%1 couldn't be made").arg(name);
            const QFileInfo info(source);
            QString file = info.fileName();
            for (int n = 2; copied.values().contains(file); ++n) file = info.completeBaseName() + "-" + QString::number(n) + "." + info.suffix();
            QFile input(source);
            QSaveFile output(directory + "/" + file);
            if (!input.open(QIODevice::ReadOnly) || !output.open(QIODevice::WriteOnly) || output.write(input.readAll()) < 0 || !output.commit()) return tr("%1 couldn't be copied").arg(file);
            copied.insert(source, file);
        }
        text += match.captured(1) + QString::fromLatin1(QUrl::toPercentEncoding(name + "/" + copied.value(source), "/")) + match.captured(3);
    }
    text += rest.mid(from);
    QSaveFile file(target);
    const QByteArray data = text.toUtf8();
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit() ? QString() : file.errorString();
}

void Desk::exportMarkdown(const QString &id) {
    m_store->save();
    const Note *note = find(id);
    if (!note || note->locked) return;
    const QString name = note->isPlainText() ? note->title : FileRules::stem(note->diskName()) + ".md";
    m_picker->saveFile(tr("Export note"), documents(), name, [this, id](const QUrl &url) {
        const Note *note = find(id);
        if (!note || note->locked) return;
        const QString error = writeMarkdown(*note, url.toLocalFile());
        error.isEmpty() ? emit m_store->toast(tr("Note exported"), false) : emit m_store->toast(tr("Export failed: %1").arg(error), true);
    });
}

void Desk::exportPdf(const QString &id, const QString &paper, const QVariantMap &style) {
    m_store->save();
    const Note *note = find(id);
    if (!note || note->locked) return;
    m_picker->saveFile(tr("Export note"), documents(), FileRules::stem(note->diskName()) + ".pdf", [=, this](const QUrl &url) {
        const Note *note = find(id);
        if (!note || note->locked) return;
        m_renderer->pdf(note->content, m_store->vault().root() + "/" + note->folder, paper, style, [this, url](const QByteArray &pdf, const QString &error) {
            QSaveFile file(url.toLocalFile());
            const bool written = error.isEmpty() && file.open(QIODevice::WriteOnly) && file.write(pdf) == pdf.size() && file.commit();
            written ? emit m_store->toast(tr("Note exported"), false) : emit m_store->toast(tr("Export failed: %1").arg(error.isEmpty() ? file.errorString() : error), true);
        });
    });
}

void Desk::changeFolder() {
    m_picker->chooseFolder(tr("Choose the notes folder"), [this](const QUrl &url) { useLocation(url.toLocalFile(), true); });
}

void Desk::addLocation() {
    m_picker->chooseFolder(tr("Add a notes folder"), [this](const QUrl &url) {
        QStringList all = m_settings->value("locations").toStringList();
        const QString current = m_settings->value("notesFolder").toString();
        for (const QString &path : {current, url.toLocalFile()})
            if (!all.contains(path)) all << path;
        m_settings->set("locations", all);
    });
}

void Desk::useLocation(const QString &path, bool remember) {
    if (path.isEmpty()) return;
    if (remember) {
        QStringList all = m_settings->value("locations").toStringList();
        if (!all.isEmpty() && !all.contains(path)) m_settings->set("locations", all << path);
        m_settings->set("notesFolder", path);
    }
    m_store->openRoot(path);
}

void Desk::removeLocation(const QString &path) {
    QStringList all = m_settings->value("locations").toStringList();
    if (all.size() < 2) return;
    all.removeAll(path);
    m_settings->set("locations", all);
    if (m_settings->value("notesFolder") == path) useLocation(all.first(), true);
}

void Desk::notify(const QString &id, const QString &title, const QString &body) {
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect("org.freedesktop.Notifications", "/org/freedesktop/Notifications", "org.freedesktop.Notifications", "ActionInvoked", this, SLOT(notificationClicked(uint,QString)));
    QDBusMessage call = QDBusMessage::createMethodCall("org.freedesktop.Notifications", "/org/freedesktop/Notifications", "org.freedesktop.Notifications", "Notify");
    call << "EdgeMark" << uint(0) << "edgemark" << title.toHtmlEscaped() << body.toHtmlEscaped() << QStringList{"default", tr("Open")}
         << QVariantMap{{"desktop-entry", "edgemark"}, {"urgency", QVariant::fromValue(uchar(1))}} << 0;
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, id, title] {
        const QDBusPendingReply<uint> reply = *watcher;
        reply.isError() ? emit m_store->toast(tr("Reminder: %1").arg(title), false) : void(m_notified.insert(reply.value(), id));
        watcher->deleteLater();
    });
}

void Desk::notificationClicked(uint id, const QString &) {
    if (const QString note = m_notified.take(id); !note.isEmpty()) emit noteWanted(note);
}
