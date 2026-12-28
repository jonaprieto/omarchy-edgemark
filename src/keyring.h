// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#pragma once

#include <QString>
#include <optional>

class Keyring {
public:
    virtual ~Keyring() = default;
    virtual std::optional<QString> read(const QString &name, QString *error = nullptr);
    virtual bool write(const QString &name, const QString &label, const QString &secret, QString *error = nullptr);
    virtual bool remove(const QString &name);
};
