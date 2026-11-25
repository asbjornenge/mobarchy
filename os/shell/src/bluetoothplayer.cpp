#include "bluetoothplayer.h"

#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDebug>

namespace {

const QString Path = QStringLiteral("/org/mobarchy/bluetooth/player");
const QString PlayerIface = QStringLiteral("org.mpris.MediaPlayer2.Player");

QDBusConnection bus() { return QDBusConnection::systemBus(); }

}  // namespace

class BluetoothPlayerAdaptor : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2.Player")

public:
    explicit BluetoothPlayerAdaptor(BluetoothPlayer *player) : QDBusAbstractAdaptor(player), m_p(player) {}

public slots:
    void Play() { with(&MediaPlayers::playPause); }
    void PlayPause() { with(&MediaPlayers::playPause); }
    void Pause() { with(&MediaPlayers::pause); }
    void Stop() { with(&MediaPlayers::pause); }
    void Next() { with(&MediaPlayers::next); }
    void Previous() { with(&MediaPlayers::previous); }

private:
    void with(void (MediaPlayers::*what)())
    {
        if (m_p->media())
            (m_p->media()->*what)();
    }

    BluetoothPlayer *m_p;
};

BluetoothPlayer::BluetoothPlayer(QObject *parent)
    : QObject(parent)
{
    new BluetoothPlayerAdaptor(this);
    if (!bus().registerObject(Path, this))
        qWarning() << "bluetooth: cannot register the player object";
}

void BluetoothPlayer::setBluetooth(Bluetooth *bluetooth)
{
    m_bluetooth = bluetooth;
    connect(bluetooth, &Bluetooth::changed, this, &BluetoothPlayer::follow);
    emit set();
    follow();
}

void BluetoothPlayer::setMedia(MediaPlayers *media)
{
    m_media = media;
    connect(media, &MediaPlayers::changed, this, &BluetoothPlayer::update);
    emit set();
    follow();
}

// Registered on the adapter there is (again when bluetoothd or the adapter comes back).
void BluetoothPlayer::follow()
{
    if (!m_bluetooth || !m_media || m_bluetooth->adapter() == m_adapter)
        return;
    m_adapter = m_bluetooth->adapter();
    if (m_adapter.isEmpty())
        return;
    m_told = properties();
    auto msg = QDBusMessage::createMethodCall(QStringLiteral("org.bluez"), m_adapter,
                                              QStringLiteral("org.bluez.Media1"),
                                              QStringLiteral("RegisterPlayer"));
    msg << QVariant::fromValue(QDBusObjectPath(Path)) << m_told;
    auto *w = new QDBusPendingCallWatcher(bus().asyncCall(msg), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (w->isError())
            qWarning() << "bluetooth: RegisterPlayer:" << w->error().message();
    });
}

QVariantMap BluetoothPlayer::properties() const
{
    QVariantMap track{{QStringLiteral("xesam:title"), m_media->title()},
                      {QStringLiteral("xesam:artist"), QStringList{m_media->artist()}},
                      {QStringLiteral("xesam:album"), m_media->album()},
                      {QStringLiteral("mpris:length"), m_media->length() * 1000}};
    return {{QStringLiteral("PlaybackStatus"), m_media->playing() ? QStringLiteral("Playing")
                                               : m_media->showing() ? QStringLiteral("Paused")
                                                                    : QStringLiteral("Stopped")},
            {QStringLiteral("Metadata"), track},
            {QStringLiteral("Position"), m_media->position() * 1000},
            {QStringLiteral("Identity"), QStringLiteral("Mobarchy")},
            {QStringLiteral("CanPlay"), true},
            {QStringLiteral("CanPause"), true},
            {QStringLiteral("CanGoNext"), true},
            {QStringLiteral("CanGoPrevious"), true},
            {QStringLiteral("CanControl"), true}};
}

// Told to BlueZ alone (the system bus need not know what plays), and only what changed: the
// position with a change of track or state, not as it runs.
void BluetoothPlayer::update()
{
    if (m_adapter.isEmpty())
        return;
    const QVariantMap now = properties();
    QVariantMap changed;
    for (auto it = now.cbegin(); it != now.cend(); ++it) {
        if (it.key() != QLatin1String("Position") && m_told.value(it.key()) != it.value())
            changed.insert(it.key(), it.value());
    }
    if (changed.isEmpty())
        return;
    changed.insert(QStringLiteral("Position"), now.value(QStringLiteral("Position")));
    m_told = now;
    auto msg = QDBusMessage::createTargetedSignal(QStringLiteral("org.bluez"), Path,
                                                  QStringLiteral("org.freedesktop.DBus.Properties"),
                                                  QStringLiteral("PropertiesChanged"));
    msg << PlayerIface << changed << QStringList();
    bus().send(msg);
}

#include "bluetoothplayer.moc"
