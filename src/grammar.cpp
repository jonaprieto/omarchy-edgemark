#include "grammar.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QProcess>
#include <QStandardPaths>

namespace {

QString dialect() {
    switch (QLocale::system().territory()) {
    case QLocale::UnitedKingdom: return "uk";
    case QLocale::Australia: return "au";
    case QLocale::Canada: return "ca";
    case QLocale::India: return "in";
    default: return "us";
    }
}

} // namespace

Grammar::Grammar(const QString &program, QObject *parent)
    : QObject(parent), m_program(program.isEmpty() ? QStandardPaths::findExecutable("harper-cli") : program) {
    m_timer.setSingleShot(true);
    m_timer.setInterval(1000);
    connect(&m_timer, &QTimer::timeout, this, &Grammar::start);
}

Grammar::~Grammar() {
    if (!m_process) return;
    m_process->disconnect(this);
    m_process->kill();
    m_process->waitForFinished(1000);
}

void Grammar::check(const QString &text) {
    if (!available()) return;
    m_text = text;
    m_timer.start();
}

void Grammar::clear() {
    m_timer.stop();
    m_text.clear();
    m_lines.clear();
}

void Grammar::start() {
    if (m_process || m_text.trimmed().isEmpty()) return;
    m_process = new QProcess(this);
    const QString text = m_text;
    connect(m_process, &QProcess::finished, this, [this, text] {
        const QByteArray out = m_process->readAllStandardOutput();
        m_process->deleteLater();
        m_process = nullptr;
        if (m_text.isEmpty()) return;
        m_lines = parse(out, text);
        emit changed();
        if (m_text != text) m_timer.start();
    });
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) return;
        m_process->deleteLater();
        m_process = nullptr;
    });
    m_process->setStandardErrorFile(QProcess::nullDevice());
    m_process->start(m_program, {"lint", "--format", "json", "--quiet", "--dialect", dialect()});
    m_process->write(text.toUtf8());
    m_process->closeWriteChannel();
}

Grammar::Lines Grammar::parse(const QByteArray &json, const QString &text) {
    Lines lines;
    const QList<uint> points = text.toUcs4();
    const QJsonArray files = QJsonDocument::fromJson(json).array();
    for (const QJsonValue &value : files.at(0).toObject().value("lints").toArray()) {
        const QJsonObject lint = value.toObject(), span = lint.value("span").toObject();
        if (lint.value("kind") == "Spelling" || lint.value("rule") == "UseTitleCase") continue;
        const int from = span.value("char_start").toInt(-1), to = span.value("char_end").toInt(-1);
        if (from < 0 || to <= from || to > points.size()) continue;
        const auto width = [&](int start, int end) { return int(QString::fromUcs4(reinterpret_cast<const char32_t *>(points.constData()) + start, end - start).size()); };
        const int start = width(0, from), length = width(from, to);
        const int begin = start == 0 ? 0 : int(text.lastIndexOf('\n', start - 1)) + 1;
        qsizetype end = text.indexOf('\n', start);
        if (end < 0) end = text.size();
        if (start + length > end) continue;
        Issue issue{start - begin, length, lint.value("message").toString(), {}};
        for (const QJsonValue &one : lint.value("suggestions").toArray()) {
            const QString suggestion = one.toString();
            const qsizetype open = suggestion.indexOf(QChar(0x201c)), close = suggestion.lastIndexOf(QChar(0x201d));
            if (suggestion.startsWith("Replace with") && open >= 0 && close > open) issue.replacements << suggestion.mid(open + 1, close - open - 1);
        }
        lines[text.mid(begin, end - begin)] << issue;
    }
    return lines;
}
