#include "protonpass.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>

#include "shell.h"

namespace {

constexpr const char *tool = "pass-cli";

bool fail(QString *error, const QString &text) {
    if (error) *error = text;
    return false;
}

} // namespace

bool ProtonPass::available() {
    return !QStandardPaths::findExecutable(tool).isEmpty();
}

bool ProtonPass::signedIn(QString *error) {
    if (!available()) return fail(error, tr("pass-cli is not installed"));
    return Shell::run(tool, {"info"}).ok() || fail(error, tr("Proton Pass isn't signed in. Run pass-cli login in a terminal."));
}

std::optional<QString> ProtonPass::read(const QString &vault, const QString &item, QString *error) {
    if (!signedIn(error)) return std::nullopt;
    const auto result = Shell::run(tool, {"item", "view", "--vault-name", vault, "--item-title", item, "--output", "json"});
    if (!result.ok()) {
        fail(error, tr("Proton Pass couldn't open the item: %1").arg(result.errorLine()));
        return std::nullopt;
    }
    static const QRegularExpression identity("AGE-SECRET-KEY-1[0-9A-Z]+");
    const auto match = identity.match(result.text());
    if (match.hasMatch()) return match.captured();
    fail(error, tr("The Proton Pass item holds no age key"));
    return std::nullopt;
}

bool ProtonPass::write(const QString &vault, const QString &item, const QString &key, QString *error) {
    if (!signedIn(error)) return false;
    const auto existing = Shell::run(tool, {"item", "view", "--vault-name", vault, "--item-title", item, "--output", "json"});
    if (existing.ok())
        return existing.text().contains(key) || fail(error, tr("Proton Pass already has an item with that name. Choose another name."));
    const QByteArray body = QJsonDocument(QJsonObject{{"title", item}, {"note", key}, {"extra_fields", QJsonArray()}}).toJson(QJsonDocument::Compact);
    const auto created = Shell::run(tool, {"item", "create", "note", "--vault-name", vault, "--from-template", "-"}, {}, 60000, {}, body);
    if (!created.ok()) return fail(error, tr("Proton Pass couldn't save the key: %1").arg(created.errorLine()));
    return read(vault, item, error) == key || (error && !error->isEmpty() ? false : fail(error, tr("The key didn't read back from Proton Pass")));
}
