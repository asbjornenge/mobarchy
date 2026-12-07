#include "playlistplayer.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>

namespace {
const QString Path = QStringLiteral("/org/mpris/MediaPlayer2");
const QString Root = QStringLiteral("org.mpris.MediaPlayer2");
const QString Player = QStringLiteral("org.mpris.MediaPlayer2.Player");
const QString Playlists = QStringLiteral("org.mpris.MediaPlayer2.Playlists");
const QString Props = QStringLiteral("org.freedesktop.DBus.Properties");

QDBusConnection bus() { return QDBusConnection::sessionBus(); }

QVariant plain(const QVariant &v)
{
    return v.canConvert<QDBusVariant>() ? v.value<QDBusVariant>().variant() : v;
}

// a{sv} as it comes in a property (an argument, not a map yet)
QVariantMap asMap(const QVariant &v)
{
    const QVariant p = plain(v);
    if (p.canConvert<QDBusArgument>()) {
        QVariantMap m;
        p.value<QDBusArgument>() >> m;
        return m;
    }
    return p.toMap();
}
}  // namespace

PlaylistPlayer::PlaylistPlayer(QObject *parent)
    : QObject(parent)
{
}

void PlaylistPlayer::setService(const QString &service)
{
    if (service == m_service)
        return;
    m_service = service;
    emit serviceChanged();
    auto *watch = new QDBusServiceWatcher(service, bus(), QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watch, &QDBusServiceWatcher::serviceOwnerChanged, this, &PlaylistPlayer::ownerChanged);
    bus().connect(service, Path, Props, QStringLiteral("PropertiesChanged"), this,
                  SLOT(propertiesChanged(QString, QVariantMap, QStringList)));
    lookActivatable();
    m_running = bus().interface()->isServiceRegistered(service);
    if (m_running)
        readAll();
    emit changed();
}

void PlaylistPlayer::lookActivatable()
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("/org/freedesktop/DBus"), QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("ListActivatableNames"));
    auto *w = new QDBusPendingCallWatcher(bus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<QStringList> r = *w;
        const bool installed = !r.isError() && r.value().contains(m_service);
        if (installed != m_installed) {
            m_installed = installed;
            emit changed();
        }
        // not running: its playlists asked for, which starts it (it goes again when idle)
        if (installed && !m_running && m_playlists.isEmpty())
            readPlaylists();
        w->deleteLater();
    });
}

void PlaylistPlayer::ownerChanged(const QString &, const QString &, const QString &newOwner)
{
    m_running = !newOwner.isEmpty();
    if (m_running) {
        readAll();
    } else {
        m_playing = false;
        lookActivatable();
    }
    emit changed();
}

void PlaylistPlayer::readAll()
{
    for (const QString &iface : {Root, Player, Playlists}) {
        QDBusMessage m = QDBusMessage::createMethodCall(m_service, Path, Props, QStringLiteral("GetAll"));
        m << iface;
        auto *w = new QDBusPendingCallWatcher(bus().asyncCall(m), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this, iface](QDBusPendingCallWatcher *w) {
            QDBusPendingReply<QVariantMap> r = *w;
            if (!r.isError())
                propertiesChanged(iface, r.value(), {});
            w->deleteLater();
        });
    }
    readPlaylists();
}

void PlaylistPlayer::readPlaylists()
{
    QDBusMessage m = QDBusMessage::createMethodCall(m_service, Path, Playlists, QStringLiteral("GetPlaylists"));
    m << 0u << 100u << QStringLiteral("UserDefined") << false;
    auto *w = new QDBusPendingCallWatcher(bus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        QDBusMessage reply = w->reply();
        w->deleteLater();
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
            return;
        // a(oss)
        const QDBusArgument arg = reply.arguments().first().value<QDBusArgument>();
        QVariantList lists;
        arg.beginArray();
        while (!arg.atEnd()) {
            QDBusObjectPath id;
            QString name, icon;
            arg.beginStructure();
            arg >> id >> name >> icon;
            arg.endStructure();
            lists.append(QVariantMap{{QStringLiteral("id"), id.path()}, {QStringLiteral("name"), name}});
        }
        arg.endArray();
        m_playlists = lists;
        emit changed();
    });
}

void PlaylistPlayer::propertiesChanged(const QString &iface, const QVariantMap &changed, const QStringList &)
{
    if (iface == Root && changed.contains(QStringLiteral("Identity")))
        m_identity = plain(changed.value(QStringLiteral("Identity"))).toString();
    if (iface == Player) {
        if (changed.contains(QStringLiteral("PlaybackStatus")))
            m_playing = plain(changed.value(QStringLiteral("PlaybackStatus"))).toString() == QLatin1String("Playing");
        if (changed.contains(QStringLiteral("Metadata")))
            takeMetadata(asMap(changed.value(QStringLiteral("Metadata"))));
    }
    if (iface == Playlists && changed.contains(QStringLiteral("ActivePlaylist")))
        takeActive(changed.value(QStringLiteral("ActivePlaylist")));
    emit this->changed();
}

void PlaylistPlayer::takeMetadata(const QVariantMap &metadata)
{
    m_title = plain(metadata.value(QStringLiteral("xesam:title"))).toString();
    const QStringList artists = plain(metadata.value(QStringLiteral("xesam:artist"))).toStringList();
    m_artist = artists.join(QStringLiteral(", "));
}

void PlaylistPlayer::takeActive(const QVariant &active)
{
    // (b(oss)): valid, the playlist
    const QVariant p = plain(active);
    if (!p.canConvert<QDBusArgument>())
        return;
    const QDBusArgument arg = p.value<QDBusArgument>();
    bool valid = false;
    QDBusObjectPath id;
    QString name, icon;
    arg.beginStructure();
    arg >> valid;
    arg.beginStructure();
    arg >> id >> name >> icon;
    arg.endStructure();
    arg.endStructure();
    m_active = valid ? id.path() : QString();
}

void PlaylistPlayer::call(const QString &iface, const QString &method, const QVariantList &args)
{
    QDBusMessage m = QDBusMessage::createMethodCall(m_service, Path, iface, method);
    m.setArguments(args);
    // (started by D-Bus if it isn't running)
    bus().asyncCall(m);
}

void PlaylistPlayer::playPause()
{
    call(Player, QStringLiteral("PlayPause"));
}

void PlaylistPlayer::activate(const QString &id)
{
    call(Playlists, QStringLiteral("ActivatePlaylist"), {QVariant::fromValue(QDBusObjectPath(id))});
}
