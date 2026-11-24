#include "bluetooth.h"

#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDebug>

using InterfaceMap = QMap<QString, QVariantMap>;
using ObjectMap = QMap<QDBusObjectPath, InterfaceMap>;
Q_DECLARE_METATYPE(InterfaceMap)
Q_DECLARE_METATYPE(ObjectMap)

namespace {

const QString Service = QStringLiteral("org.bluez");
const QString AdapterIface = QStringLiteral("org.bluez.Adapter1");
const QString DeviceIface = QStringLiteral("org.bluez.Device1");
const QString BatteryIface = QStringLiteral("org.bluez.Battery1");
const QString PropertiesIface = QStringLiteral("org.freedesktop.DBus.Properties");
const QString AgentPath = QStringLiteral("/org/mobarchy/bluetooth/agent");

QDBusConnection bus() { return QDBusConnection::systemBus(); }

}  // namespace

// The pairing agent BlueZ calls during pairing. It registers as DisplayYesNo: devices
// without a display or keys still pair "just works", a car or a computer shows a code for the
// owner to compare, a keyboard gets one to type. Only for what the owner started from the
// shell, or while the phone is visible.
class BluetoothAgent : public QObject, protected QDBusContext
{
    Q_OBJECT

public:
    explicit BluetoothAgent(Bluetooth *bt) : QObject(bt), m_bt(bt) {}

    void reject(const QString &why)
    {
        sendErrorReply(QStringLiteral("org.bluez.Error.Rejected"), why);
    }
    // The reply comes with the owner's answer.
    void ask(const QDBusObjectPath &device, const QString &code)
    {
        if (!m_bt->mayPair(device.path())) {
            reject(QStringLiteral("pairing not started on this phone"));
            return;
        }
        setDelayedReply(true);
        m_bt->askPairing(device.path(), code, message());
    }

    Bluetooth *m_bt;
};

class BluetoothAgentAdaptor : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.bluez.Agent1")

public:
    explicit BluetoothAgentAdaptor(BluetoothAgent *agent) : QDBusAbstractAdaptor(agent), m_a(agent) {}

public slots:
    void Release() {}
    QString RequestPinCode(const QDBusObjectPath &) { m_a->reject(QStringLiteral("PIN codes are not supported yet")); return {}; }
    void DisplayPinCode(const QDBusObjectPath &device, const QString &code)
    {
        if (m_a->m_bt->mayPair(device.path()))
            m_a->m_bt->showCode(device.path(), code);
        else
            m_a->reject(QStringLiteral("pairing not started on this phone"));
    }
    uint RequestPasskey(const QDBusObjectPath &) { m_a->reject(QStringLiteral("this phone shows codes")); return 0; }
    void DisplayPasskey(const QDBusObjectPath &device, uint code, ushort)
    {
        if (m_a->m_bt->mayPair(device.path()))
            m_a->m_bt->showCode(device.path(), sixDigits(code));
    }
    void RequestConfirmation(const QDBusObjectPath &device, uint code) { m_a->ask(device, sixDigits(code)); }
    void RequestAuthorization(const QDBusObjectPath &device)
    {
        if (!m_a->m_bt->startedHere(device.path()))
            m_a->ask(device, {});
    }
    void AuthorizeService(const QDBusObjectPath &device, const QString &)
    {
        if (!m_a->m_bt->paired(device.path()))
            m_a->reject(QStringLiteral("not paired"));
    }
    void Cancel() { m_a->m_bt->cancelPairing(); }

private:
    static QString sixDigits(uint code) { return QStringLiteral("%1").arg(code, 6, 10, QLatin1Char('0')); }

    BluetoothAgent *m_a;
};

Bluetooth::Bluetooth(QObject *parent)
    : QObject(parent)
{
    qDBusRegisterMetaType<InterfaceMap>();
    qDBusRegisterMetaType<ObjectMap>();

    auto *agent = new BluetoothAgent(this);
    new BluetoothAgentAdaptor(agent);
    if (!bus().registerObject(AgentPath, agent))
        qWarning() << "bluetooth: cannot register the pairing agent object";

    auto *watcher = new QDBusServiceWatcher(Service, bus(), QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceRegistered, this, &Bluetooth::serviceUp);
    connect(watcher, &QDBusServiceWatcher::serviceUnregistered, this, &Bluetooth::serviceDown);

    bus().connect(Service, QStringLiteral("/"), QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                  QStringLiteral("InterfacesAdded"), this,
                  SLOT(interfacesAdded(QDBusObjectPath, QMap<QString, QVariantMap>)));
    bus().connect(Service, QStringLiteral("/"), QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                  QStringLiteral("InterfacesRemoved"), this, SLOT(interfacesRemoved(QDBusObjectPath, QStringList)));
    // Any object's properties: adapters and devices.
    bus().connect(Service, QString(), PropertiesIface, QStringLiteral("PropertiesChanged"), this,
                  SLOT(propertiesChanged(QString, QVariantMap, QStringList, QDBusMessage)));
    load();
}

void Bluetooth::serviceUp()
{
    load();
}

void Bluetooth::serviceDown()
{
    m_objects.clear();
    m_adapter.clear();
    m_busy.clear();
    m_pairing.clear();
    m_pairingRequest = {};
    m_accepted.clear();
    rebuild();
}

void Bluetooth::load()
{
    auto msg = QDBusMessage::createMethodCall(Service, QStringLiteral("/"),
                                              QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                                              QStringLiteral("GetManagedObjects"));
    auto *w = new QDBusPendingCallWatcher(bus().asyncCall(msg), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        QDBusPendingReply<ObjectMap> reply = *w;
        if (reply.isError())
            return;  // bluetoothd not running: the watcher brings us back
        m_objects.clear();
        const ObjectMap objects = reply.value();
        for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
            for (auto i = it.value().cbegin(); i != it.value().cend(); ++i)
                m_objects[it.key().path()][i.key()] = i.value();
        }
        const bool hadAdapter = !m_adapter.isEmpty();
        m_adapter.clear();
        for (auto it = m_objects.cbegin(); it != m_objects.cend(); ++it) {
            if (it->contains(AdapterIface) && (m_adapter.isEmpty() || it.key() < m_adapter))
                m_adapter = it.key();
        }
        if (!m_adapter.isEmpty() && !hadAdapter)
            registerAgent();
        if (m_wantDiscovery)
            setDiscovery(true);
        if (m_wantVisible)
            setVisible(true);
        rebuild();
    });
}

void Bluetooth::registerAgent()
{
    auto msg = QDBusMessage::createMethodCall(Service, QStringLiteral("/org/bluez"),
                                              QStringLiteral("org.bluez.AgentManager1"),
                                              QStringLiteral("RegisterAgent"));
    msg << QVariant::fromValue(QDBusObjectPath(AgentPath)) << QStringLiteral("DisplayYesNo");
    auto *w = new QDBusPendingCallWatcher(bus().asyncCall(msg), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (w->isError() && w->error().name() != QLatin1String("org.bluez.Error.AlreadyExists")) {
            qWarning() << "bluetooth: RegisterAgent:" << w->error().message();
            return;
        }
        auto def = QDBusMessage::createMethodCall(Service, QStringLiteral("/org/bluez"),
                                                  QStringLiteral("org.bluez.AgentManager1"),
                                                  QStringLiteral("RequestDefaultAgent"));
        def << QVariant::fromValue(QDBusObjectPath(AgentPath));
        bus().asyncCall(def);
    });
}

void Bluetooth::interfacesAdded(const QDBusObjectPath &path, const QMap<QString, QVariantMap> &interfaces)
{
    for (auto it = interfaces.cbegin(); it != interfaces.cend(); ++it)
        m_objects[path.path()][it.key()] = it.value();
    if (interfaces.contains(AdapterIface) && m_adapter.isEmpty()) {
        m_adapter = path.path();
        registerAgent();
        if (m_wantDiscovery)
            setDiscovery(true);
        if (m_wantVisible)
            setVisible(true);
    }
    rebuild();
}

void Bluetooth::interfacesRemoved(const QDBusObjectPath &path, const QStringList &interfaces)
{
    auto it = m_objects.find(path.path());
    if (it == m_objects.end())
        return;
    for (const QString &i : interfaces)
        it->remove(i);
    if (it->isEmpty())
        m_objects.erase(it);
    if (path.path() == m_adapter && interfaces.contains(AdapterIface)) {
        m_adapter.clear();
        load();  // another adapter, if any
    }
    m_busy.remove(path.path());
    if (interfaces.contains(DeviceIface) && m_pairing.value(QStringLiteral("path")) == path.path())
        endPairing();
    rebuild();
}

void Bluetooth::propertiesChanged(const QString &interface, const QVariantMap &changed,
                                  const QStringList &invalidated, const QDBusMessage &message)
{
    auto it = m_objects.find(message.path());
    if (it == m_objects.end() || !it->contains(interface))
        return;
    QVariantMap &props = (*it)[interface];
    for (auto c = changed.cbegin(); c != changed.cend(); ++c)
        props.insert(c.key(), c.value());
    for (const QString &k : invalidated)
        props.remove(k);
    if (interface == AdapterIface && message.path() == m_adapter && changed.contains(QStringLiteral("Powered"))
        && changed.value(QStringLiteral("Powered")).toBool()) {
        if (m_wantDiscovery)
            setDiscovery(true);
        if (m_wantVisible)
            setVisible(true);
    }
    if (interface == DeviceIface && changed.contains(QStringLiteral("Paired"))) {
        if (m_pairing.value(QStringLiteral("path")) == message.path())
            endPairing();
        // Paired from the other side: trusted, as one paired from here, so it may connect by
        // itself next time.
        if (changed.value(QStringLiteral("Paired")).toBool() && m_accepted == message.path()) {
            m_accepted.clear();
            trust(message.path());
        }
    }
    rebuild();
}

bool Bluetooth::powered() const
{
    return m_objects.value(m_adapter).value(AdapterIface).value(QStringLiteral("Powered")).toBool();
}

bool Bluetooth::discovering() const
{
    return m_objects.value(m_adapter).value(AdapterIface).value(QStringLiteral("Discovering")).toBool();
}

QStringList Bluetooth::connectedNames() const
{
    QStringList names;
    for (const QVariant &v : m_devices) {
        const QVariantMap d = v.toMap();
        if (d.value(QStringLiteral("connected")).toBool())
            names << d.value(QStringLiteral("name")).toString();
    }
    return names;
}

QString Bluetooth::nameOf(const QString &path) const
{
    const QVariantMap d = m_objects.value(path).value(DeviceIface);
    return d.value(QStringLiteral("Alias"), d.value(QStringLiteral("Address"))).toString();
}

void Bluetooth::rebuild()
{
    struct Entry {
        QVariantMap map;
        int rank;    // 0 connected, 1 paired, 2 other
        int signal;
    };
    QList<Entry> entries;
    const QString prefix = m_adapter + QLatin1Char('/');
    for (auto it = m_objects.cbegin(); it != m_objects.cend(); ++it) {
        if (m_adapter.isEmpty() || !it.key().startsWith(prefix) || !it->contains(DeviceIface))
            continue;
        const QVariantMap d = it->value(DeviceIface);
        const bool paired = d.value(QStringLiteral("Paired")).toBool();
        // Devices around that don't tell their name (beacons, phones' random addresses) are noise.
        if (!paired && !d.contains(QStringLiteral("Name")))
            continue;
        const bool connected = d.value(QStringLiteral("Connected")).toBool();
        const QVariantMap battery = it->value(BatteryIface);
        QVariantMap m;
        m[QStringLiteral("path")] = it.key();
        m[QStringLiteral("address")] = d.value(QStringLiteral("Address"));
        m[QStringLiteral("name")] = d.value(QStringLiteral("Alias"), d.value(QStringLiteral("Address")));
        m[QStringLiteral("icon")] = d.value(QStringLiteral("Icon"));
        m[QStringLiteral("paired")] = paired;
        m[QStringLiteral("connected")] = connected;
        m[QStringLiteral("busy")] = m_busy.contains(it.key());
        m[QStringLiteral("battery")] = battery.contains(QStringLiteral("Percentage"))
            ? battery.value(QStringLiteral("Percentage")).toInt() : -1;
        entries.append({m, connected ? 0 : paired ? 1 : 2,
                        d.value(QStringLiteral("RSSI"), -1000).toInt()});
    }
    std::sort(entries.begin(), entries.end(), [](const Entry &a, const Entry &b) {
        if (a.rank != b.rank)
            return a.rank < b.rank;
        if (a.rank == 2 && a.signal != b.signal)
            return a.signal > b.signal;
        return a.map.value(QStringLiteral("name")).toString().localeAwareCompare(
                   b.map.value(QStringLiteral("name")).toString()) < 0;
    });
    m_devices.clear();
    for (const Entry &e : std::as_const(entries))
        m_devices << e.map;
    emit changed();
}

void Bluetooth::setDiscovery(bool on)
{
    m_wantDiscovery = on;
    if (m_adapter.isEmpty() || (on && !powered()) || on == discovering())
        return;
    auto msg = QDBusMessage::createMethodCall(Service, m_adapter, AdapterIface,
                                              on ? QStringLiteral("StartDiscovery") : QStringLiteral("StopDiscovery"));
    bus().asyncCall(msg);  // InProgress / NotReady are fine: Discovering tells the truth
}

void Bluetooth::call(const QString &path, const QString &interface, const QString &method,
                     const QString &what, const QVariantList &args)
{
    auto msg = QDBusMessage::createMethodCall(Service, path, interface, method);
    msg.setArguments(args);
    // Pairing and connecting can take a while (the device may need to wake up).
    auto *w = new QDBusPendingCallWatcher(bus().asyncCall(msg, 60000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, path, method, what](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (w->isError()) {
            m_busy.remove(path);
            if (m_pairing.value(QStringLiteral("path")) == path)
                endPairing();
            rebuild();
            if (w->error().name() != QLatin1String("org.bluez.Error.AuthenticationCanceled"))
                emit failed(nameOf(path), what + QStringLiteral(": ") + w->error().message());
            return;
        }
        if (method == QLatin1String("Pair")) {
            // Trusted: it may connect by itself next time, without asking.
            trust(path);
            call(path, DeviceIface, QStringLiteral("Connect"), tr("Connecting failed"));
            return;
        }
        m_busy.remove(path);
        rebuild();
    });
}

void Bluetooth::activate(const QString &path)
{
    const QVariantMap d = m_objects.value(path).value(DeviceIface);
    if (d.isEmpty() || m_busy.contains(path))
        return;
    if (d.value(QStringLiteral("Connected")).toBool()) {
        disconnectDevice(path);
        return;
    }
    m_busy.insert(path);
    rebuild();
    if (d.value(QStringLiteral("Paired")).toBool())
        call(path, DeviceIface, QStringLiteral("Connect"), tr("Connecting failed"));
    else
        call(path, DeviceIface, QStringLiteral("Pair"), tr("Pairing failed"));
}

void Bluetooth::disconnectDevice(const QString &path)
{
    call(path, DeviceIface, QStringLiteral("Disconnect"), tr("Disconnecting failed"));
}

void Bluetooth::forget(const QString &path)
{
    if (m_adapter.isEmpty())
        return;
    call(m_adapter, AdapterIface, QStringLiteral("RemoveDevice"), tr("Forgetting failed"),
         {QVariant::fromValue(QDBusObjectPath(path))});
}

void Bluetooth::cancelPairing()
{
    m_busy.clear();
    m_accepted.clear();
    endPairing();
}

bool Bluetooth::visible() const
{
    return m_objects.value(m_adapter).value(AdapterIface).value(QStringLiteral("Discoverable")).toBool();
}

QString Bluetooth::name() const
{
    return m_objects.value(m_adapter).value(AdapterIface).value(QStringLiteral("Alias")).toString();
}

void Bluetooth::setVisible(bool on)
{
    m_wantVisible = on;
    if (!on && !m_pairing.isEmpty() && !startedHere(m_pairing.value(QStringLiteral("path")).toString()))
        answerPairing(false);
    if (m_adapter.isEmpty() || (on && !powered()) || on == visible())
        return;
    // (BlueZ's own timeout, three minutes, also ends it.)
    auto msg = QDBusMessage::createMethodCall(Service, m_adapter, PropertiesIface, QStringLiteral("Set"));
    msg << AdapterIface << QStringLiteral("Discoverable") << QVariant::fromValue(QDBusVariant(on));
    bus().asyncCall(msg);
}

bool Bluetooth::paired(const QString &path) const
{
    return m_objects.value(path).value(DeviceIface).value(QStringLiteral("Paired")).toBool();
}

void Bluetooth::trust(const QString &path)
{
    auto msg = QDBusMessage::createMethodCall(Service, path, PropertiesIface, QStringLiteral("Set"));
    msg << DeviceIface << QStringLiteral("Trusted") << QVariant::fromValue(QDBusVariant(true));
    bus().asyncCall(msg);
}

void Bluetooth::askPairing(const QString &path, const QString &code, const QDBusMessage &request)
{
    if (!m_pairing.isEmpty())
        answerPairing(false);  // one at a time: the newer
    m_pairingRequest = request;
    m_pairing = {{QStringLiteral("path"), path}, {QStringLiteral("name"), nameOf(path)},
                 {QStringLiteral("code"), code}, {QStringLiteral("answer"), true}};
    emit changed();
}

void Bluetooth::showCode(const QString &path, const QString &code)
{
    if (m_pairing.value(QStringLiteral("answer")).toBool())
        answerPairing(false);
    m_pairing = {{QStringLiteral("path"), path}, {QStringLiteral("name"), nameOf(path)},
                 {QStringLiteral("code"), code}, {QStringLiteral("answer"), false}};
    emit changed();
}

void Bluetooth::answerPairing(bool accept)
{
    if (m_pairing.isEmpty())
        return;
    const QString path = m_pairing.value(QStringLiteral("path")).toString();
    if (!m_pairing.value(QStringLiteral("answer")).toBool()) {
        // a code shown: there is only giving up
        if (!accept)
            bus().asyncCall(QDBusMessage::createMethodCall(Service, path, DeviceIface,
                                                           QStringLiteral("CancelPairing")));
    } else if (accept) {
        if (!startedHere(path))
            m_accepted = path;
        bus().send(m_pairingRequest.createReply());
    } else {
        bus().send(m_pairingRequest.createErrorReply(QStringLiteral("org.bluez.Error.Rejected"),
                                                     QStringLiteral("refused by the owner")));
    }
    endPairing();
}

void Bluetooth::endPairing()
{
    m_pairing.clear();
    m_pairingRequest = {};
    emit changed();
}

#include "bluetooth.moc"
