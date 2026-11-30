// Hyprland's own IPC, where the Wayland protocols don't reach (laptop mode's fullscreen): its
// events (.socket2.sock: "fullscreen>>1") and its commands (.socket.sock: "dispatch ...",
// "j/activewindow"), in $XDG_RUNTIME_DIR/hypr/$HYPRLAND_INSTANCE_SIGNATURE.
#pragma once

#include <QLocalSocket>
#include <QObject>
#include <QTimer>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

class Hyprland : public QObject
{
    Q_OBJECT
    QML_ELEMENT

public:
    explicit Hyprland(QObject *parent = nullptr);

    // A command ("fullscreenstate 1 2"), to the window in front; Hyprland's answer ("ok")
    Q_INVOKABLE QString dispatch(const QString &args);
    // A query, as JSON ("activewindow", "clients"); null if Hyprland can't be asked
    Q_INVOKABLE QVariant query(const QString &what);
    // A command of Mobarchy's plugin ("mobarchy-textinput"), and its answer
    Q_INVOKABLE QString command(const QString &name) { return QString::fromUtf8(request(name.toUtf8())).trimmed(); }

signals:
    // a window went fullscreen, or came out of it (on the workspace in view)
    void fullscreenEvent();
    // windows opened, closed or moved, another one or workspace in front, a monitor on or off
    void windowsChanged();
    // a monitor added or removed (the phone folded or unfolded)
    void monitorsChanged();
    // A finger held still on an app (Mobarchy's plugin says so, ADR 0056): the monitor, and
    // where on it in logical pixels.
    void held(const QString &monitor, int x, int y);
    // A finger lifted from an app after a touch that was no hold.
    void touched();

private:
    QString socketPath(const QString &name) const;
    QByteArray request(const QByteArray &command);
    void listen();
    QLocalSocket m_events;
    QByteArray m_pending;
    QTimer m_retry;
};
