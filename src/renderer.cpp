// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#include "renderer.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

namespace {

QString findProgram() {
    const QDir here(QCoreApplication::applicationDirPath());
    for (const QString &path : {here.filePath("edgemark-render"), here.filePath("../lib/edgemark/edgemark-render")})
        if (QFileInfo(path).isExecutable()) return QDir::cleanPath(path);
    return {};
}

} // namespace

Renderer::Renderer(const QString &program, const QString &cache, QObject *parent)
    : QObject(parent), m_program(program.isEmpty() ? findProgram() : program),
      m_cache(cache.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/edgemark" : cache) {}

Renderer::~Renderer() {
    if (!m_process) return;
    m_process->disconnect(this);
    m_process->closeWriteChannel();
    if (!m_process->waitForFinished(2000)) m_process->kill();
    m_process->waitForFinished(1000);
}

void Renderer::draw(const QString &kind, const QString &source, const QVariantMap &style) {
    const QByteArray look = QJsonDocument(QJsonObject::fromVariantMap(style)).toJson(QJsonDocument::Compact);
    const QString name = QCryptographicHash::hash(kind.toUtf8() + '\0' + look + '\0' + source.toUtf8(), QCryptographicHash::Sha256).toHex();
    const QString path = m_cache + "/" + name + ".png";
    if (const QImage cached(path); !cached.isNull()) {
        emit drawn(kind, source, QUrl::fromLocalFile(path).toString(), cached.text("width").toInt(), cached.text("height").toInt(), {});
        return;
    }
    send({{"kind", kind}, {"source", source}, {"style", style}}, 10000, [=, this](const QVariantMap &result) {
        const QString error = result.value("error").toString();
        if (!error.isEmpty()) return emit drawn(kind, source, {}, 0, 0, error);
        QImage image = QImage::fromData(QByteArray::fromBase64(result.value("png").toByteArray()));
        image.setText("width", result.value("width").toString());
        image.setText("height", result.value("height").toString());
        QDir().mkpath(m_cache);
        QSaveFile file(path);
        if (image.isNull() || !file.open(QIODevice::WriteOnly) || !image.save(&file, "PNG") || !file.commit())
            return emit drawn(kind, source, {}, 0, 0, tr("The picture couldn't be kept: %1").arg(file.errorString()));
        emit drawn(kind, source, QUrl::fromLocalFile(path).toString(), result.value("width").toInt(), result.value("height").toInt(), {});
    });
}

void Renderer::pdf(const QString &markdown, const QString &folder, const QString &paper, const QVariantMap &style,
                   const std::function<void(const QByteArray &, const QString &)> &done) {
    send({{"kind", "pdf"}, {"source", markdown}, {"folder", folder}, {"paper", paper}, {"style", style}}, 60000, [done](const QVariantMap &result) {
        done(QByteArray::fromBase64(result.value("pdf").toByteArray()), result.value("error").toString());
    });
}

void Renderer::send(QVariantMap job, int timeoutMs, const Done &done) {
    const QString id = QString::number(++m_next);
    m_waiting.insert(id, done);
    if (m_program.isEmpty()) return finish(id, {{"error", tr("edgemark-render is missing, reinstall EdgeMark")}});
    if (!m_process) {
        m_process = new QProcess(this);
        m_process->setProcessChannelMode(QProcess::SeparateChannels);
        m_process->setStandardErrorFile(QProcess::nullDevice());
        connect(m_process, &QProcess::readyReadStandardOutput, this, [this] {
            m_output += m_process->readAllStandardOutput();
            for (qsizetype end; (end = m_output.indexOf('\n')) >= 0;) {
                const QVariantMap result = QJsonDocument::fromJson(m_output.left(end)).object().toVariantMap();
                m_output.remove(0, end + 1);
                finish(result.value("id").toString(), result);
            }
        });
        auto ended = [this] {
            if (!m_process) return;
            m_process->deleteLater();
            m_process = nullptr;
            m_output.clear();
            for (const QString &waiting : m_waiting.keys()) finish(waiting, {{"error", tr("The drawing helper stopped")}});
        };
        connect(m_process, &QProcess::finished, this, ended);
        connect(m_process, &QProcess::errorOccurred, this, [ended](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) ended();
        });
        m_process->start(m_program, {});
    }
    job["id"] = id;
    if (m_process) m_process->write(QJsonDocument(QJsonObject::fromVariantMap(job)).toJson(QJsonDocument::Compact) + '\n');
    QTimer::singleShot(timeoutMs, this, [this, id] { finish(id, {{"error", tr("This took too long to draw")}}); });
}

void Renderer::finish(const QString &id, const QVariantMap &result) {
    if (const Done done = m_waiting.take(id)) done(result);
}
