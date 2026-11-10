#include "webnotifier.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusReply>
#include <QVariantMap>

namespace {
const QString Service = QStringLiteral("org.freedesktop.Notifications");
const QString Path = QStringLiteral("/org/freedesktop/Notifications");
}

WebNotifier::WebNotifier(QObject *parent)
    : QObject(parent)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(Service, Path, Service, QStringLiteral("ActionInvoked"), this, SLOT(onActionInvoked(uint,QString)));
    bus.connect(Service, Path, Service, QStringLiteral("NotificationClosed"), this, SLOT(onClosed(uint,uint)));
}

uint WebNotifier::post(const QString &title, const QString &body, const QString &app)
{
    QDBusMessage m = QDBusMessage::createMethodCall(Service, Path, Service, QStringLiteral("Notify"));
    m << app << uint(0) << app << title << body
      << QStringList{QStringLiteral("default"), QString()}
      << QVariantMap{{QStringLiteral("desktop-entry"), app}} << int(-1);
    const QDBusReply<uint> reply = QDBusConnection::sessionBus().call(m, QDBus::Block, 2000);
    return reply.isValid() ? reply.value() : 0;
}

void WebNotifier::close(uint id)
{
    QDBusMessage m = QDBusMessage::createMethodCall(Service, Path, Service, QStringLiteral("CloseNotification"));
    m << id;
    QDBusConnection::sessionBus().asyncCall(m);
}

void WebNotifier::onActionInvoked(uint id, const QString &)
{
    emit activated(id);
}

void WebNotifier::onClosed(uint id, uint)
{
    emit closed(id);
}
