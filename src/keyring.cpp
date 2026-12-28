// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#include "keyring.h"

#include "shell.h"

std::optional<QString> Keyring::read(const QString &name, QString *error) {
    const auto result = Shell::run("secret-tool", {"lookup", "application", "edgemark", "name", name}, {}, 120000);
    if (result.ok() && !result.text().isEmpty()) return result.text();
    if (error && !result.err.trimmed().isEmpty()) *error = result.errorLine();
    return std::nullopt;
}

bool Keyring::write(const QString &name, const QString &label, const QString &secret, QString *error) {
    const auto result = Shell::run("secret-tool", {"store", "--label", label, "application", "edgemark", "name", name}, {}, 120000, {},
                                   secret.toUtf8());
    if (!result.ok() && error) *error = result.errorLine();
    return result.ok();
}

bool Keyring::remove(const QString &name) {
    return Shell::run("secret-tool", {"clear", "application", "edgemark", "name", name}).ok();
}
