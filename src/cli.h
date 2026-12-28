// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#pragma once

#include <QStringList>

#include "settings.h"

namespace Cli {
bool needsWindow(const QStringList &arguments);
int run(const QStringList &arguments, Settings &settings);
QString serverName();
bool tell(const QString &message);
} // namespace Cli
