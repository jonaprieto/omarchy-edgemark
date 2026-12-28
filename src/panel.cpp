// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#include "panel.h"

#include <LayerShellQt/window.h>
#include <QEvent>
#include <QGuiApplication>
#include <QPainter>
#include <QRasterWindow>
#include <QScreen>

using Layer = LayerShellQt::Window;

class EdgeStrip : public QRasterWindow {
public:
    EdgeStrip(Panel *panel, Settings *settings, QScreen *screen, const QString &side) : m_panel(panel), m_settings(settings), m_side(side) {
        setScreen(screen);
        setFlags(Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus);
        QSurfaceFormat format;
        format.setAlphaBufferSize(8);
        setFormat(format);
        resize(1, screen->size().height());
        Layer *layer = Layer::get(this);
        layer->setScope("edgemark-edge");
        layer->setLayer(Layer::LayerTop);
        layer->setAnchors(Layer::Anchors(Layer::AnchorTop | Layer::AnchorBottom | (side == "left" ? Layer::AnchorLeft : Layer::AnchorRight)));
        layer->setExclusiveZone(-1);
        layer->setKeyboardInteractivity(Layer::KeyboardInteractivityNone);
        layer->setActivateOnShow(false);
        layer->setScreen(screen);
        layer->setDesiredSize(QSize(1, 0));
        const int margin = settings->value("excludeCorners").toBool() ? 48 : 0;
        layer->setMargins(QMargins(0, margin, 0, margin));
        m_rest.setSingleShot(true);
        QObject::connect(&m_rest, &QTimer::timeout, this, [this] { m_panel->edgeTouched(m_side, this->screen()); });
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.setCompositionMode(QPainter::CompositionMode_Source);
        painter.fillRect(QRect(QPoint(), size()), Qt::transparent);
    }
    bool event(QEvent *event) override {
        const bool closing = m_panel->isOpen() && m_settings->value("dismissal") == "toggle";
        if (event->type() == QEvent::Enter) m_rest.start(int(m_settings->value(closing ? "toggleDelay" : "activationDelay").toDouble() * 1000));
        if (event->type() == QEvent::Leave) m_rest.stop();
        return QRasterWindow::event(event);
    }

private:
    Panel *m_panel;
    Settings *m_settings;
    QString m_side;
    QTimer m_rest;
};

Panel::Panel(Settings *settings, QObject *parent)
    : QObject(parent), m_settings(settings), m_layered(QGuiApplication::platformName().startsWith("wayland")) {
    m_leave.setSingleShot(true);
    connect(&m_leave, &QTimer::timeout, this, [this] {
        if (m_pointerLeft || m_focusLost) hide();
    });
    connect(m_settings, &Settings::edited, this, [this](const QString &key) {
        if (key == "panelWidth" && m_window && m_open) placeWindow(m_window->screen());
        if (key == "edge" || key == "edgeActivation" || key == "excludeCorners" || key == "seamEdges") rebuildStrips();
    });
    connect(qGuiApp, &QGuiApplication::screenAdded, this, &Panel::rebuildStrips);
    connect(qGuiApp, &QGuiApplication::screenRemoved, this, &Panel::rebuildStrips, Qt::QueuedConnection);
    rebuildStrips();
}

Panel::~Panel() {
    qDeleteAll(m_strips);
}

void Panel::setWindow(QQuickWindow *window) {
    m_window = window;
    window->installEventFilter(this);
    connect(window, &QWindow::activeChanged, this, [this] { focusChanged(m_window && m_window->isActive()); });
    if (!m_layered) return;
    window->setFlags(Qt::FramelessWindowHint);
    window->setColor(Qt::transparent);
    Layer *layer = Layer::get(window);
    layer->setScope("edgemark");
    layer->setLayer(Layer::LayerTop);
    layer->setExclusiveZone(0);
    layer->setKeyboardInteractivity(Layer::KeyboardInteractivityOnDemand);
    layer->setActivateOnShow(true);
}

void Panel::placeWindow(QScreen *screen) {
    if (!m_window || !m_layered) return;
    if (!screen) screen = m_window->screen();
    const int width = std::min(m_settings->value("panelWidth").toInt(), screen->size().width());
    Layer *layer = Layer::get(m_window);
    layer->setAnchors(Layer::Anchors(Layer::AnchorTop | Layer::AnchorBottom | (m_side == "left" ? Layer::AnchorLeft : Layer::AnchorRight)));
    layer->setDesiredSize(QSize(width, 0));
    m_window->resize(width, screen->size().height());
}

bool Panel::sharedEdge(const QRect &screen, const QList<QRect> &all, const QString &side) {
    for (const QRect &other : all) {
        const bool overlaps = other.top() <= screen.bottom() && other.bottom() >= screen.top();
        if (other != screen && overlaps && (side == "left" ? other.right() + 1 == screen.left() : other.left() == screen.right() + 1)) return true;
    }
    return false;
}

void Panel::rebuildStrips() {
    qDeleteAll(m_strips);
    m_strips.clear();
    if (!m_layered || !m_settings->value("edgeActivation").toBool()) return;
    const QString edge = m_settings->value("edge").toString();
    QList<QRect> all;
    for (const QScreen *screen : QGuiApplication::screens()) all << screen->geometry();
    for (QScreen *screen : QGuiApplication::screens())
        for (const QString side : {"left", "right"}) {
            if (edge != "both" && edge != side) continue;
            if (!m_settings->value("seamEdges").toBool() && sharedEdge(screen->geometry(), all, side)) continue;
            m_strips << new EdgeStrip(this, m_settings, screen, side);
            m_strips.last()->show();
        }
}

void Panel::edgeTouched(const QString &side, QScreen *screen) {
    if (!m_open) return show(side, screen);
    if (m_settings->value("dismissal") == "toggle" && side == m_side && !m_pinned && !m_held) hide();
}

void Panel::setSide(const QString &side) {
    if (side == m_side) return;
    m_side = side;
    emit sideChanged();
}

void Panel::show(const QString &side, QScreen *screen) {
    if (!m_window) return;
    m_leave.stop();
    m_pointerLeft = m_focusLost = m_active = m_inside = false;
    const QString edge = m_settings->value("edge").toString();
    if (!m_open) setSide(!side.isEmpty() ? side : edge == "left" ? "left" : "right");
    if (m_layered && !m_window->isVisible()) {
        Layer *layer = Layer::get(m_window);
        layer->setWantsToBeOnActiveScreen(!screen);
        if (screen) {
            layer->setScreen(screen);
            m_window->setScreen(screen);
        }
        placeWindow(screen);
    }
    m_window->show();
    m_window->requestActivate();
    if (m_open) return;
    m_open = true;
    emit openChanged();
}

void Panel::hide() {
    if (!m_open) return;
    m_leave.stop();
    m_open = false;
    emit openChanged();
}

void Panel::hidden() {
    if (!m_open && m_window) m_window->hide();
}

void Panel::toggle() {
    m_open ? hide() : show();
}

void Panel::setPinned(bool pinned) {
    if (m_pinned == pinned) return;
    m_pinned = pinned;
    emit pinnedChanged();
    maybeLeave();
}

void Panel::setHeld(bool held) {
    if (m_held == held) return;
    m_held = held;
    emit heldChanged();
    maybeLeave();
}

void Panel::pointerInside(bool inside) {
    m_inside = inside;
    m_pointerLeft = !inside && m_settings->value("autoHide").toBool();
    if (inside) m_focusLost = false;
    maybeLeave();
}

void Panel::focusChanged(bool active) {
    m_focusLost = m_active && !active && !m_inside && m_settings->value("hideOnClickOutside").toBool();
    m_active = active;
    maybeLeave();
}

void Panel::maybeLeave() {
    const bool automatic = m_settings->value("dismissal") == "auto";
    if (m_open && automatic && !m_pinned && !m_held && (m_pointerLeft || m_focusLost)) m_leave.start(int(m_settings->value("hideDelay").toDouble() * 1000));
    else m_leave.stop();
}

bool Panel::eventFilter(QObject *watched, QEvent *event) {
    if (watched == m_window) {
        if (event->type() == QEvent::Enter) pointerInside(true);
        if (event->type() == QEvent::Leave) pointerInside(false);
        if (event->type() == QEvent::Close && m_layered) hide();
    }
    return QObject::eventFilter(watched, event);
}
