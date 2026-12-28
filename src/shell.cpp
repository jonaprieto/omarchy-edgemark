// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#include "shell.h"

#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>

QString Shell::Result::errorLine() const {
    const QStringList lines = QString::fromUtf8(err).split('\n', Qt::SkipEmptyParts);
    for (auto it = lines.crbegin(); it != lines.crend(); ++it)
        if (!it->trimmed().isEmpty()) return it->trimmed();
    return QString("exit status %1").arg(status);
}

Shell::Result Shell::run(const QString &tool, const QStringList &arguments, const QString &directory, int timeoutMs,
                         const QMap<QString, QString> &extra, const QByteArray &input) {
    const QString program = QStandardPaths::findExecutable(tool);
    if (program.isEmpty()) return {127, {}, (tool + " is not installed").toUtf8()};
    QProcess process;
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert("GIT_TERMINAL_PROMPT", "0");
    environment.insert("GH_PROMPT_DISABLED", "1");
    environment.insert("GH_NO_UPDATE_NOTIFIER", "1");
    environment.insert("LC_ALL", "C.UTF-8");
    for (auto it = extra.begin(); it != extra.end(); ++it) environment.insert(it.key(), it.value());
    process.setProcessEnvironment(environment);
    if (!directory.isEmpty()) process.setWorkingDirectory(directory);
    if (input.isEmpty()) process.setStandardInputFile(QProcess::nullDevice());
    process.start(program, arguments);
    if (!process.waitForStarted()) return {126, {}, process.errorString().toUtf8()};
    if (!input.isEmpty()) {
        process.write(input);
        process.closeWriteChannel();
    }
    if (!process.waitForFinished(timeoutMs)) {
        process.terminate();
        if (!process.waitForFinished(2000)) {
            process.kill();
            process.waitForFinished(2000);
        }
        return {-1, process.readAllStandardOutput(),
                process.readAllStandardError() + QString("\n%1 timed out after %2s").arg(tool).arg(timeoutMs / 1000).toUtf8()};
    }
    const int status = process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1;
    return {status, process.readAllStandardOutput(), process.readAllStandardError()};
}
