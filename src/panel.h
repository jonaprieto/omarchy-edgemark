// Ported from EdgeMark (GPL-3.0, Ender-Wang and Jonathan Prieto-Cubides).
#pragma once

#include <QPointer>
#include <QQuickWindow>
#include <QTimer>

#include "settings.h"

class EdgeStrip;

class Panel : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool open READ isOpen NOTIFY openChanged)
    Q_PROPERTY(bool pinned READ pinned WRITE setPinned NOTIFY pinnedChanged)
    Q_PROPERTY(bool held READ held WRITE setHeld NOTIFY heldChanged)
    Q_PROPERTY(bool layered READ layered CONSTANT)
    Q_PROPERTY(QString side READ side NOTIFY sideChanged)

public:
    explicit Panel(Settings *settings, QObject *parent = nullptr);
    ~Panel() override;

    void setWindow(QQuickWindow *window);
    bool isOpen() const { return m_open; }
    bool pinned() const { return m_pinned; }
    void setPinned(bool pinned);
    bool held() const { return m_held; }
    void setHeld(bool held);
    bool layered() const { return m_layered; }
    QString side() const { return m_side; }

    Q_INVOKABLE void show(const QString &side = {}, QScreen *screen = nullptr);
    Q_INVOKABLE void hide();
    Q_INVOKABLE void toggle();
    Q_INVOKABLE void hidden();
    void edgeTouched(const QString &side, QScreen *screen);
    void pointerInside(bool inside);
    void focusChanged(bool active);

    static bool sharedEdge(const QRect &screen, const QList<QRect> &all, const QString &side);

signals:
    void openChanged();
    void pinnedChanged();
    void heldChanged();
    void sideChanged();

private:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void setSide(const QString &side);
    void placeWindow(QScreen *screen);
    void rebuildStrips();
    void maybeLeave();

    Settings *m_settings;
    QPointer<QQuickWindow> m_window;
    QList<EdgeStrip *> m_strips;
    QTimer m_leave;
    QString m_side = "right";
    bool m_open = false, m_pinned = false, m_held = false, m_layered = false, m_inside = false, m_active = false;
    bool m_pointerLeft = false, m_focusLost = false;
};
