// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#include <QFile>
#include <QGuiApplication>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPageLayout>
#include <QSocketNotifier>
#include <QTimer>
#include <QUrl>
#include <QWebEnginePage>
#include <QWebEngineProfile>
#include <QWebEngineSettings>
#include <QWebEngineUrlRequestInterceptor>
#include <cstdio>
#include <unistd.h>

namespace {

class Offline : public QWebEngineUrlRequestInterceptor {
public:
    void interceptRequest(QWebEngineUrlRequestInfo &info) override {
        static const QStringList local{"qrc", "data", "file", "blob", "about"};
        info.block(!local.contains(info.requestUrl().scheme()));
    }
};

void answer(const QJsonObject &result) {
    const QByteArray line = QJsonDocument(result).toJson(QJsonDocument::Compact) + '\n';
    fwrite(line.constData(), 1, size_t(line.size()), stdout);
    fflush(stdout);
}

class Page : public QWebEnginePage {
public:
    using QWebEnginePage::QWebEnginePage;
    std::function<void(const QJsonObject &)> done;

protected:
    void javaScriptConsoleMessage(JavaScriptConsoleMessageLevel, const QString &message, int, const QString &) override {
        if (message.startsWith("EDGEMARK ")) done(QJsonDocument::fromJson(message.mid(9).toUtf8()).object());
    }
};

const char *css = "body{font-family:%1;font-size:11pt;line-height:1.5;color:#1f1f1f;background:#fff}h1{font-size:20pt}h2{font-size:16pt}h3{font-size:13pt}"
                  "h1,h2,h3{line-height:1.25;break-after:avoid}pre{background:#f4f4f5;padding:10px;border-radius:4px;white-space:pre-wrap;break-inside:avoid}"
                  "code{font-family:monospace;font-size:9.5pt}blockquote{margin-left:0;padding-left:12px;border-left:3px solid #ccc;color:#555}"
                  "table{border-collapse:collapse}td,th{border:1px solid #ccc;padding:4px 10px}img,svg{max-width:100%;height:auto}mark{background:#fff2a8}"
                  "li:has(>input){list-style:none}.hljs-comment{color:#6a737d}.hljs-keyword,.hljs-meta{color:#a626a4}.hljs-string{color:#3a7d1f}"
                  ".hljs-number,.hljs-literal{color:#b35900}.hljs-title{color:#1f5fbf}.hljs-type,.hljs-built_in,.hljs-attr{color:#8a5a00}";

} // namespace

int main(int argc, char *argv[]) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QTWEBENGINE_CHROMIUM_FLAGS", "--disable-gpu");
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QGuiApplication app(argc, argv);
    QWebEngineProfile profile;
    Offline offline;
    profile.setUrlRequestInterceptor(&offline);
    Page page(&profile);
    QWebEnginePage paper(&profile);
    paper.settings()->setAttribute(QWebEngineSettings::JavascriptEnabled, false);

    QHash<QString, QJsonObject> printing;
    QList<QJsonObject> waiting;
    bool ready = false;
    QTimer idle;
    idle.setSingleShot(true);
    idle.setInterval(60000);
    QObject::connect(&idle, &QTimer::timeout, &app, &QCoreApplication::quit);
    idle.start();

    page.done = [&](const QJsonObject &result) {
        const QString id = result["id"].toString();
        if (!printing.contains(id) || result.contains("error")) {
            printing.remove(id);
            return answer(result);
        }
        const QJsonObject job = printing.take(id);
        const QString font = job["style"].toObject()["font"].toString();
        const QString html = "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><style>" + QString(css).arg(font) + "</style></head><body>" + result["html"].toString() + "</body></html>";
        QObject::connect(&paper, &QWebEnginePage::loadFinished, &app, [&paper, job, id](bool) {
            const QPageLayout layout(QPageSize(job["paper"].toString() == "Letter" ? QPageSize::Letter : QPageSize::A4), QPageLayout::Portrait, QMarginsF(54, 54, 54, 54), QPageLayout::Point);
            paper.printToPdf([id](const QByteArray &pdf) {
                answer(pdf.isEmpty() ? QJsonObject{{"id", id}, {"error", "The PDF could not be made"}} : QJsonObject{{"id", id}, {"pdf", QString::fromLatin1(pdf.toBase64())}});
            }, layout);
        }, Qt::SingleShotConnection);
        paper.setHtml(html, QUrl::fromLocalFile(job["folder"].toString() + "/"));
    };
    auto start = [&](const QJsonObject &job) {
        if (job["kind"].toString() == "pdf") printing.insert(job["id"].toString(), job);
        page.runJavaScript("run(" + QString::fromUtf8(QJsonDocument(job).toJson(QJsonDocument::Compact)).replace(QChar(0x2028), "\\u2028").replace(QChar(0x2029), "\\u2029") + ")");
    };
    QObject::connect(&page, &QWebEnginePage::loadFinished, &app, [&](bool ok) {
        if (!ok) return app.exit(1);
        ready = true;
        for (const QJsonObject &job : std::as_const(waiting)) start(job);
        waiting.clear();
    });
    page.load(QUrl("qrc:/render/page.html"));

    QByteArray input;
    QSocketNotifier notifier(STDIN_FILENO, QSocketNotifier::Read);
    QObject::connect(&notifier, &QSocketNotifier::activated, &app, [&] {
        char buffer[65536];
        const ssize_t got = ::read(STDIN_FILENO, buffer, sizeof buffer);
        if (got <= 0) return app.quit();
        input.append(buffer, got);
        for (qsizetype end; (end = input.indexOf('\n')) >= 0;) {
            const QJsonObject job = QJsonDocument::fromJson(input.left(end)).object();
            input.remove(0, end + 1);
            idle.start();
            ready ? start(job) : waiting.append(job);
        }
    });
    return app.exec();
}
