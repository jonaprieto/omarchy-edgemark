// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#pragma once

#include <QKeySequence>
#include <QLocalServer>
#include <QQmlApplicationEngine>
#include <memory>

#include "desk.h"
#include "grammar.h"
#include "look.h"
#include "panel.h"
#include "spelling.h"
#include "translator.h"

class KeyNames : public QObject {
    Q_OBJECT

public:
    Q_INVOKABLE static QString name(int key, int modifiers) {
        return QKeySequence(QKeyCombination(Qt::KeyboardModifiers(modifiers) & ~Qt::KeypadModifier, Qt::Key(key))).toString(QKeySequence::PortableText);
    }
};

class App : public QObject {
    Q_OBJECT

public:
    struct Parts {
        Settings *settings;
        Keyring *keyring;
        Theme *theme;
        Translator *translator;
        FilePicker *picker;
        IdeBridge *bridge = nullptr;
        QString autostartFile, cache;
    };

    explicit App(const Parts &parts, QObject *parent = nullptr);
    ~App() override;

    bool load();
    bool listen(const QString &name);
    void obey(const QString &message);

    QQuickWindow *window() const { return m_window; }
    Store store;
    Renderer renderer;
    Desk desk;
    Look look;
    Panel panel;
    Spelling spelling;
    Grammar grammar;
    KeyNames keyNames;
    QQmlApplicationEngine engine;

private:
    QLocalServer m_server;
    QQuickWindow *m_window = nullptr;
};
