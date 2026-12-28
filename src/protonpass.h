#pragma once

#include <QCoreApplication>
#include <QString>
#include <optional>

class ProtonPass {
    Q_DECLARE_TR_FUNCTIONS(ProtonPass)

public:
    static bool available();
    static std::optional<QString> read(const QString &vault, const QString &item, QString *error = nullptr);
    static bool write(const QString &vault, const QString &item, const QString &key, QString *error = nullptr);

private:
    static bool signedIn(QString *error);
};
