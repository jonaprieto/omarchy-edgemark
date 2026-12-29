// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#include "app.h"

#include <QLocalSocket>
#include <QQmlContext>

#include "markdown.h"

App::App(const Parts &parts, QObject *parent)
    : QObject(parent), store(parts.settings, parts.keyring, parts.bridge), renderer({}, parts.cache),
      desk(&store, parts.settings, &renderer, parts.picker, parts.autostartFile), look(parts.theme, parts.settings), panel(parts.settings) {
    qmlRegisterType<Markdown>("EdgeMark", 1, 0, "Markdown");
    connect(parts.translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    QQmlContext *context = engine.rootContext();
    context->setContextProperty("translator", parts.translator);
    context->setContextProperty("settings", parts.settings);
    context->setContextProperty("store", &store);
    context->setContextProperty("desk", &desk);
    context->setContextProperty("look", &look);
    context->setContextProperty("panel", &panel);
    context->setContextProperty("renderer", &renderer);
    context->setContextProperty("spelling", &spelling);
    context->setContextProperty("grammar", &grammar);
    context->setContextProperty("keyNames", &keyNames);
    connect(&panel, &Panel::openChanged, this, [this] { panel.isOpen() ? store.shown() : store.hidden(); });
    connect(&desk, &Desk::noteWanted, this, [this](const QString &id) {
        panel.show();
        store.openNote(id, true);
    });
    connect(&m_server, &QLocalServer::newConnection, this, [this] {
        while (QLocalSocket *socket = m_server.nextPendingConnection()) {
            auto read = [this, socket] {
                while (socket->canReadLine()) obey(QString::fromUtf8(socket->readLine()).trimmed());
            };
            connect(socket, &QLocalSocket::readyRead, this, read);
            connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
            read();
        }
    });
    store.openRoot(parts.settings->value("notesFolder").toString());
}

App::~App() {
    emit store.flushEditor();
    delete m_window;
    store.quit();
}

bool App::load() {
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty()) return false;
    m_window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    panel.setWindow(m_window);
    return true;
}

bool App::listen(const QString &name) {
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    if (m_server.listen(name)) return true;
    QLocalServer::removeServer(name);
    return m_server.listen(name);
}

void App::obey(const QString &message) {
    if (message == "open") panel.show();
    else if (message == "toggle") panel.toggle();
    else if (message == "hide") panel.hide();
    else if (message == "reload") store.reload();
}
