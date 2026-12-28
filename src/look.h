// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#pragma once

#include <QQmlPropertyMap>

#include "settings.h"
#include "theme.h"

class Look : public QQmlPropertyMap {
    Q_OBJECT

public:
    Look(const Theme *theme, const Settings *settings, QObject *parent = nullptr);
    void refresh();

private:
    const Theme *m_theme;
    const Settings *m_settings;
};
