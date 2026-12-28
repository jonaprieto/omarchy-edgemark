// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#pragma once

#include <QList>
#include <QSet>
#include <QStringList>
#include <functional>
#include <optional>

namespace SecretGuard {

struct Scores {
    double credentials = 0, privateData = 0;
};
struct Verdict {
    QString path;
    QStringList reasons;
    QString hash;
    bool viaRules = false;
    bool held() const { return !reasons.isEmpty(); }
};
struct Item {
    QString path, text;
};
struct Review {
    QList<Verdict> verdicts;
    bool scorerAvailable = true;
};
using Scorer = std::function<std::optional<Scores>(const QString &text)>;

bool isEncrypted(const QString &path);
bool isEncrypted(const QString &path, const QString &text);
QString contentHash(const QString &path, const QString &text);
QStringList ruleHits(const QString &text);
QString addedLines(const QString &diff);
Review review(const QList<Item> &items, const Scorer &scorer, bool strict = false, const QSet<QString> &allowed = {});

std::optional<QByteArray> ask(const QString &token, const QByteArray &body);
QByteArray requestBody(const QString &text);
std::optional<Scores> parseScores(const QByteArray &data);
Scorer jev(const std::function<QString()> &key);

} // namespace SecretGuard
