// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#include "secretguard.h"

#include <QCryptographicHash>
#include <QEventLoop>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <future>

namespace SecretGuard {
namespace {

struct Rule {
    QString reason;
    QRegularExpression pattern;
};

const QList<Rule> &rules() {
    static const QList<Rule> list{
        {"private key block", QRegularExpression("-----BEGIN [A-Z ]*PRIVATE KEY-----")},
        {"AWS access key id", QRegularExpression("AKIA[0-9A-Z]{16}")},
        {"GitHub token", QRegularExpression("gh[pousr]_[A-Za-z0-9]{36,}")},
        {"GitHub token", QRegularExpression("github_pat_[A-Za-z0-9_]{20,}")},
        {"API secret key", QRegularExpression("sk-[A-Za-z0-9_-]{20,}")},
        {"Slack token", QRegularExpression("xox[baprs]-[A-Za-z0-9-]{10,}")},
        {"JSON web token", QRegularExpression("eyJ[A-Za-z0-9_-]{10,}\\.[A-Za-z0-9_-]{10,}\\.[A-Za-z0-9_-]{10,}")},
    };
    return list;
}

QString wordAround(const QString &text, qsizetype start, qsizetype end) {
    while (start > 0 && !text[start - 1].isSpace()) --start;
    while (end < text.size() && !text[end].isSpace()) ++end;
    return text.mid(start, end - start);
}

} // namespace

bool isEncrypted(const QString &path) {
    return path.endsWith(".age");
}

bool isEncrypted(const QString &path, const QString &text) {
    return isEncrypted(path) && text.startsWith("-----BEGIN AGE ENCRYPTED FILE-----");
}

QString contentHash(const QString &path, const QString &text) {
    return QString::fromLatin1(QCryptographicHash::hash((path + "\n" + text).toUtf8(), QCryptographicHash::Sha256).toHex());
}

QStringList ruleHits(const QString &text) {
    QStringList reasons;
    for (const Rule &rule : rules()) {
        if (reasons.contains(rule.reason)) continue;
        for (auto it = rule.pattern.globalMatch(text); it.hasNext();) {
            const auto match = it.next();
            if (wordAround(text, match.capturedStart(), match.capturedEnd()).contains("EXAMPLE")) continue;
            reasons << rule.reason;
            break;
        }
    }
    return reasons;
}

QString addedLines(const QString &diff) {
    bool inHunk = false;
    QStringList lines;
    for (const QString &line : diff.split('\n')) {
        if (line.startsWith("@@")) inHunk = true;
        else if (line.startsWith("diff --git")) inHunk = false;
        else if (inHunk && line.startsWith('+')) lines << line.mid(1);
    }
    return lines.join('\n');
}

Review review(const QList<Item> &items, const Scorer &scorer, bool strict, const QSet<QString> &allowed) {
    constexpr qsizetype width = 4, maxCharacters = 8000;
    const double credentialsLimit = strict ? .2 : .4, privateLimit = strict ? .3 : .6;
    Review result;
    QList<std::pair<qsizetype, QString>> pending;
    for (const Item &item : items) {
        if (item.text.trimmed().isEmpty()) continue;
        Verdict verdict{item.path, {}, contentHash(item.path, item.text), false};
        if (allowed.contains(verdict.hash)) continue;
        verdict.reasons = ruleHits(item.text);
        verdict.viaRules = verdict.held();
        if (!verdict.held()) pending << std::pair(result.verdicts.size(), item.text.left(maxCharacters));
        result.verdicts << verdict;
    }
    for (qsizetype from = 0; from < pending.size(); from += width) {
        std::vector<std::pair<qsizetype, std::future<std::optional<Scores>>>> running;
        for (const auto &[index, text] : pending.mid(from, width))
            running.emplace_back(index, std::async(std::launch::async, scorer, text));
        for (auto &[index, future] : running) {
            const auto scores = future.get();
            if (!scores) {
                result.scorerAvailable = false;
                continue;
            }
            if (scores->credentials >= credentialsLimit) result.verdicts[index].reasons << "possible credential";
            if (scores->privateData >= privateLimit) result.verdicts[index].reasons << "possible private personal data";
        }
    }
    return result;
}

QByteArray requestBody(const QString &text) {
    const QJsonObject credentials{{"type", "noul"}, {"instructions", "Does `text` contain a real credential that grants access to a system (password, API key, access token, private key, recovery phrase)? Placeholders, examples, hashes of public commits, and prose ABOUT passwords do not count."}};
    const QJsonObject privateData{{"type", "noul"}, {"instructions", "Does `text` contain private personal data about a real individual (home address, national ID number, medical or bank account details) that should not be shared publicly?"}};
    return QJsonDocument(QJsonObject{{"state", QJsonObject{{"text", text}}}, {"model", "jev-latest"},
                                     {"questions", QJsonObject{{"has_credentials", credentials}, {"has_private_data", privateData}}}})
        .toJson(QJsonDocument::Compact);
}

std::optional<Scores> parseScores(const QByteArray &data) {
    const QJsonObject answers = QJsonDocument::fromJson(data).object().value("answers").toObject();
    const QJsonValue credentials = answers.value("has_credentials").toObject().value("noul");
    const QJsonValue privateData = answers.value("has_private_data").toObject().value("noul");
    if (!credentials.isDouble() || !privateData.isDouble()) return std::nullopt;
    return Scores{credentials.toDouble(), privateData.toDouble()};
}

std::optional<QByteArray> ask(const QString &token, const QByteArray &body) {
    if (token.trimmed().isEmpty()) return std::nullopt;
    QNetworkRequest request(QUrl("https://api.typesafe.ai/v1/systemone"));
    request.setTransferTimeout(20000);
    request.setRawHeader("Authorization", "Bearer " + token.trimmed().toUtf8());
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    QNetworkAccessManager network;
    for (int attempt = 0; attempt < 2; ++attempt) {
        QEventLoop loop;
        std::unique_ptr<QNetworkReply> reply(network.post(request, body));
        QObject::connect(reply.get(), &QNetworkReply::finished, &loop, &QEventLoop::quit);
        loop.exec();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 200) return reply->readAll();
        if (status > 0 && status < 500) return std::nullopt;
    }
    return std::nullopt;
}

Scorer jev(const std::function<QString()> &key) {
    return [key](const QString &text) -> std::optional<Scores> {
        const auto answer = ask(key ? key() : QString(), requestBody(text));
        return answer ? parseScores(*answer) : std::nullopt;
    };
}

} // namespace SecretGuard
