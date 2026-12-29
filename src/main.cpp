// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#include <QGuiApplication>
#include <QIcon>
#include <QQuickStyle>
#include <QSocketNotifier>
#include <QTimer>
#include <csignal>
#include <sys/eventfd.h>
#include <unistd.h>

#include "app.h"
#include "cli.h"
#include "portalfilepicker.h"

namespace {

constexpr const char *version = "0.1.2";

void lookAndQuit(App &app, const QString &shot) {
    QQuickWindow *window = app.window();
    const QStringList size = qEnvironmentVariable("OMARCHY_LOOK_SIZE").split('x');
    if (size.size() == 2) window->resize(size[0].toInt(), size[1].toInt());
    if (const QString page = qEnvironmentVariable("EDGEMARK_LOOK_NOTE"); !page.isEmpty()) QMetaObject::invokeMethod(&app.store, "openTodo", Q_ARG(QString, page));
    const QStringList keys = qEnvironmentVariable("OMARCHY_LOOK_KEYS").split(' ', Qt::SkipEmptyParts);
    for (int i = 0; i < keys.size(); ++i)
        QTimer::singleShot(800 + i * 300, &app, [window, key = QKeySequence(keys[i])] {
            for (QObject *shortcut : window->findChildren<QObject *>())
                if (qstrcmp(shortcut->metaObject()->className(), "QQuickShortcut") == 0 && shortcut->property("enabled").toBool()
                    && QKeySequence(shortcut->property("sequence").toString()) == key) {
                    QMetaObject::invokeMethod(shortcut, "activated");
                    break;
                }
        });
    const int delay = qEnvironmentVariableIsSet("OMARCHY_LOOK_DELAY_MS") ? qEnvironmentVariableIntValue("OMARCHY_LOOK_DELAY_MS") : 1500;
    QTimer::singleShot(800 + int(keys.size()) * 300 + delay, &app, [window, shot] {
        window->grabWindow().save(shot);
        QCoreApplication::quit();
    });
}

int quitPipe = -1;

void quitOnSignals(QCoreApplication &app) {
    const int file = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (file < 0) return;
    quitPipe = file;
    auto *notifier = new QSocketNotifier(file, QSocketNotifier::Read, &app);
    QObject::connect(notifier, &QSocketNotifier::activated, &app, [notifier] {
        notifier->setEnabled(false);
        QCoreApplication::quit();
    });
    struct sigaction action {};
    action.sa_flags = SA_RESTART | SA_RESETHAND;
    action.sa_handler = [](int) {
        const quint64 one = 1;
        [[maybe_unused]] const auto written = write(quitPipe, &one, sizeof one);
    };
    for (int one : {SIGTERM, SIGINT, SIGHUP}) sigaction(one, &action, nullptr);
}

} // namespace

int main(int argc, char *argv[]) {
    QStringList arguments;
    for (int i = 1; i < argc; ++i) arguments << QString::fromLocal8Bit(argv[i]);
    QCoreApplication::setApplicationName("edgemark");
    QCoreApplication::setApplicationVersion(version);

    if (!Cli::needsWindow(arguments)) {
        QCoreApplication app(argc, argv);
        Settings settings;
        return Cli::run(arguments, settings);
    }

    const QString command = arguments.value(0, "open"), shot = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT");
    if (shot.isEmpty()) {
        QCoreApplication probe(argc, argv);
        if (Cli::tell(command)) return 0;
        if (command == "hide") return 0;
    }

    QGuiApplication app(argc, argv);
    app.setDesktopFileName("edgemark");
    app.setWindowIcon(QIcon::fromTheme("edgemark", QIcon(":/edgemark.svg")));
    app.setQuitOnLastWindowClosed(false);
    QQuickStyle::setStyle("Material");

    Translator translator;
    app.installTranslator(&translator);
    Theme theme;
    Settings settings;
    Keyring keyring;
    PortalFilePicker picker;
    IdeBridge bridge;
    App edgemark({&settings, &keyring, &theme, &translator, &picker, shot.isEmpty() ? &bridge : nullptr, {}, {}});
    if (!edgemark.load()) return 1;
    quitOnSignals(app);
    if (!shot.isEmpty()) {
        edgemark.panel.show();
        lookAndQuit(edgemark, shot);
    } else {
        if (!edgemark.listen(Cli::serverName())) qWarning("edgemark: another copy may be running");
        if (command != "start") edgemark.panel.show();
    }
    return app.exec();
}
