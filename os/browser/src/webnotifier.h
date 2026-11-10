// A page's notifications (the web's Notification API, and Web Push through a service worker)
// as the phone's own: org.freedesktop.Notifications, which the shell shows. A tap on one
// comes back as activated(), for the page's click handler.
#pragma once

#include <QObject>
#include <QtQml/qqmlregistration.h>

class WebNotifier : public QObject
{
    Q_OBJECT
    QML_ELEMENT

public:
    explicit WebNotifier(QObject *parent = nullptr);
    // Shows it; the id to tell it by (0: it could not be shown). app: the desktop entry's id,
    // for the icon and for what a tap opens.
    Q_INVOKABLE uint post(const QString &title, const QString &body, const QString &app);
    Q_INVOKABLE void close(uint id);

signals:
    void activated(uint id);
    void closed(uint id);

private slots:
    void onActionInvoked(uint id, const QString &action);
    void onClosed(uint id, uint reason);
};
