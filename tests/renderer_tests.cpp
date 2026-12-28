#include <QImage>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

#include "renderer.h"

class RendererTests : public QObject {
    Q_OBJECT

private:
    const QVariantMap m_style{{"font", "sans-serif"}, {"size", 16}, {"dark", true}, {"background", "#1e1e2e"}, {"surface", "#313244"},
                              {"text", "#ff0000"}, {"accent", "#cba6f7"}, {"muted", "#a6adc8"}};

private slots:
    void drawingAndPrinting() {
        QTemporaryDir dir;
        Renderer renderer({}, dir.filePath("cache"));
        QHash<QString, QVariantList> results;
        connect(&renderer, &Renderer::drawn, this, [&](const QString &kind, const QString &source, const QString &url, int width, int height, const QString &error) {
            results.insert(kind + ":" + source, {url, width, height, error});
        });
        const QString good = "mermaid:graph TD\nA[Hello] --> B[World]", bad = "mermaid:graph TD\nA[[[", formula = "math:\\frac{a}{b}", wrong = "math:\\frac{a";
        for (const QString &job : {good, bad, formula, wrong}) renderer.draw(job.section(':', 0, 0), job.section(':', 1), m_style);
        QImage picture(32, 32, QImage::Format_RGB32);
        picture.fill(Qt::blue);
        QVERIFY(picture.save(dir.filePath("pic.png")));
        QByteArray pdf;
        QString problem = "waiting";
        renderer.pdf("# Title\n\n$x^2$ **bold** `$a$`\n\n```mermaid\ngraph TD\nA-->B\n```\n\n![p](pic.png)<script>document.body.innerHTML=''</script>\n", dir.path(), "A4", m_style,
                     [&](const QByteArray &data, const QString &error) { pdf = data; problem = error; });
        QTRY_COMPARE_WITH_TIMEOUT(results.size(), 4, 30000);
        QTRY_COMPARE_WITH_TIMEOUT(problem, "", 30000);
        QVERIFY(pdf.startsWith("%PDF") && pdf.size() > 5000);
        for (const QString &job : {good, formula}) {
            QCOMPARE(results[job][3].toString(), "");
            const QImage image(QUrl(results[job][0].toString()).toLocalFile());
            QVERIFY(image.width() >= results[job][1].toInt() && results[job][2].toInt() > 10);
            bool red = false;
            for (int y = 0; y < image.height(); ++y)
                for (int x = 0; x < image.width(); ++x) red |= image.pixelColor(x, y).alpha() > 200 && image.pixelColor(x, y).red() > 200 && image.pixelColor(x, y).green() < 60;
            QVERIFY2(red, qPrintable(job));
        }
        QVERIFY(!results[bad][3].toString().isEmpty());
        QVERIFY(!results[wrong][3].toString().isEmpty());
        results.clear();
        Renderer cached("/nonexistent", dir.filePath("cache"));
        connect(&cached, &Renderer::drawn, this, [&](const QString &kind, const QString &source, const QString &url) { results.insert(kind + ":" + source, {url}); });
        cached.draw("math", "\\frac{a}{b}", m_style);
        QVERIFY(!results[formula][0].toString().isEmpty());
        if (qEnvironmentVariableIsSet("KEEP_RENDERS")) {
            QDir().mkpath(qEnvironmentVariable("KEEP_RENDERS"));
            for (const QFileInfo &file : QDir(dir.filePath("cache")).entryInfoList(QDir::Files)) QFile::copy(file.filePath(), qEnvironmentVariable("KEEP_RENDERS") + "/" + file.fileName());
            QFile out(qEnvironmentVariable("KEEP_RENDERS") + "/out.pdf");
            if (out.open(QIODevice::WriteOnly)) out.write(pdf);
        }
    }

    void formulasWorkOffline() {
        QTemporaryDir dir;
        Renderer renderer({}, dir.path());
        QHash<QString, QString> errors;
        connect(&renderer, &Renderer::drawn, this, [&](const QString &, const QString &source, const QString &, int, int, const QString &error) { errors.insert(source, error); });
        const QStringList sources{"\\boldsymbol{\\alpha}", "\\ce{H2O}", "\\cancel{x}", "\\color{red}{x}", "\\bra{x}", "\\unicode{x2603}"};
        for (const QString &source : sources) renderer.draw("math", source, m_style);
        QTRY_COMPARE_WITH_TIMEOUT(errors.size(), sources.size(), 30000);
        for (const QString &source : sources) QVERIFY2(errors[source].isEmpty(), qPrintable(source + ": " + errors[source]));
    }

    void aMissingHelperIsReported() {
        QTemporaryDir dir;
        Renderer renderer("/nonexistent/helper", dir.path());
        QSignalSpy drawn(&renderer, &Renderer::drawn);
        renderer.draw("math", "x", m_style);
        QTRY_COMPARE(drawn.count(), 1);
        QVERIFY(!drawn.first()[5].toString().isEmpty());
    }
};

QTEST_MAIN(RendererTests)
#include "renderer_tests.moc"
