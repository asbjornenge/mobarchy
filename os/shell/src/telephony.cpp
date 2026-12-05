#include "telephony.h"

#include "mmshandler.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QCryptographicHash>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QUuid>
#include <QLoggingCategory>
#include <QMimeDatabase>
#include <QStandardPaths>
#include <QTimer>

Q_LOGGING_CATEGORY(lcTel, "mobarchy.telephony")

// ofono lists objects (modems, calls) as an array of (path, properties).
struct OfonoObject {
    QDBusObjectPath path;
    QVariantMap properties;
};
Q_DECLARE_METATYPE(OfonoObject)
using OfonoObjectList = QList<OfonoObject>;

const QDBusArgument &operator>>(const QDBusArgument &arg, OfonoObject &o)
{
    arg.beginStructure();
    arg >> o.path >> o.properties;
    arg.endStructure();
    return arg;
}
QDBusArgument &operator<<(QDBusArgument &arg, const OfonoObject &o)
{
    arg.beginStructure();
    arg << o.path << o.properties;
    arg.endStructure();
    return arg;
}

namespace {

const QString Service = QStringLiteral("org.ofono");
const QString Manager = QStringLiteral("org.ofono.Manager");
const QString ModemIface = QStringLiteral("org.ofono.Modem");
const QString SimIface = QStringLiteral("org.ofono.SimManager");
const QString NetIface = QStringLiteral("org.ofono.NetworkRegistration");
const QString CallManagerIface = QStringLiteral("org.ofono.VoiceCallManager");
const QString CallIface = QStringLiteral("org.ofono.VoiceCall");
const QString MessageIface = QStringLiteral("org.ofono.MessageManager");
const QString DataIface = QStringLiteral("org.ofono.ConnectionManager");
const QString ContextIface = QStringLiteral("org.ofono.ConnectionContext");

QDBusConnection bus() { return QDBusConnection::systemBus(); }

// ofono's SIM "Retries" (a{sy}) — how many PIN tries are left — is not read yet (the
// a{sy} demarshalling needs care); pinRetries stays -1 (unknown) for now.
int retriesFor(const QVariant &, const QString &) { return -1; }

// the digits of a phone number ("+47 912 34 567" -> "4791234567")
QString digits(const QString &number)
{
    QString d;
    for (const QChar c : number)
        if (c.isDigit())
            d += c;
    return d;
}

// a value in an a{sv} may arrive as a QDBusArgument (an array, a nested dict); read it as a
// string list when that is what it is (e.g. the modem's Interfaces).
QStringList asStringList(const QVariant &v)
{
    if (v.canConvert<QStringList>())
        return v.toStringList();
    if (v.canConvert<QDBusArgument>())
        return qdbus_cast<QStringList>(v.value<QDBusArgument>());
    return {};
}

// A fire-and-forget method call; `onError` reports a failure through failed().
void call(const QString &path, const QString &iface, const QString &method,
          const QVariantList &args, Telephony *t, const QString &what)
{
    QDBusMessage m = QDBusMessage::createMethodCall(Service, path, iface, method);
    m.setArguments(args);
    auto *w = new QDBusPendingCallWatcher(bus().asyncCall(m), t);
    QObject::connect(w, &QDBusPendingCallWatcher::finished, t, [t, what](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<> r = *w;
        if (r.isError()) {
            qCWarning(lcTel) << what << "failed:" << r.error().name() << r.error().message();
            emit t->failed(what, r.error().message());
        }
        w->deleteLater();
    });
}

}  // namespace

QList<Telephony *> Telephony::s_all;

Telephony::Telephony(QObject *parent)
    : QObject(parent)
{
    s_all.append(this);
    connect(this, &QObject::destroyed, this, [this] { s_all.removeAll(this); });
    // MMS (ADR 0055): the instance that keeps the messages is who the MMS engine hands them
    // to (its `keeper` is set as it is made: looked at once that is done)
    QTimer::singleShot(0, this, [this] {
        if (m_keeper)
            (new MmsHandler(this))->registerOnBus();
    });
    // The messages are a file that several write (the shell's instance: an SMS in, an MMS
    // fetched, a status; the agent) and several show (Messages is a process of its own):
    // whoever shows them follows the file. Told of an SMS by the modem alone, Messages showed
    // nothing of a picture message that had come and been fetched until it was started again
    // (2026-11-13). (The file is replaced, not written into: its directory is what changes.)
    {
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
                            + QStringLiteral("/mobarchy");
        QDir().mkpath(dir);
        const QString file = dir + QStringLiteral("/messages.json");
        auto *files = new QFileSystemWatcher({dir}, this);
        auto *settle = new QTimer(this);
        settle->setSingleShot(true);
        settle->setInterval(150);
        connect(settle, &QTimer::timeout, this, &Telephony::messagesChanged);
        connect(files, &QFileSystemWatcher::directoryChanged, this,
                [file, settle, seen = QFileInfo(file).lastModified()]() mutable {
            const QDateTime now = QFileInfo(file).lastModified();
            if (now == seen)
                return;
            seen = now;
            settle->start();
        });
    }
    qDBusRegisterMetaType<OfonoObject>();
    qDBusRegisterMetaType<OfonoObjectList>();

    auto *watcher = new QDBusServiceWatcher(Service, bus(), QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceRegistered, this, &Telephony::serviceUp);
    connect(watcher, &QDBusServiceWatcher::serviceUnregistered, this, &Telephony::serviceDown);

    bus().connect(Service, QStringLiteral("/"), Manager, QStringLiteral("ModemAdded"), this,
                  SLOT(modemAdded(QDBusObjectPath, QVariantMap)));
    bus().connect(Service, QStringLiteral("/"), Manager, QStringLiteral("ModemRemoved"), this,
                  SLOT(modemRemoved(QDBusObjectPath)));
    findModems();

    // the device's call audio, on the session bus
    const QString ca = QStringLiteral("org.mobarchy.CallAudio");
    auto *caWatch = new QDBusServiceWatcher(ca, QDBusConnection::sessionBus(),
                                            QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(caWatch, &QDBusServiceWatcher::serviceOwnerChanged, this, &Telephony::readCallAudio);
    QDBusConnection::sessionBus().connect(ca, QStringLiteral("/org/mobarchy/CallAudio"),
        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"), this,
        SLOT(callAudioChanged(QString, QVariantMap, QStringList)));
    readCallAudio();
}

void Telephony::readCallAudio()
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.mobarchy.CallAudio"),
        QStringLiteral("/org/mobarchy/CallAudio"), QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("GetAll"));
    m << QStringLiteral("org.mobarchy.CallAudio");
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<QVariantMap> r = *w;
        m_callAudio = !r.isError();
        if (m_callAudio)
            callAudioChanged(QString(), r.value(), {});
        else
            emit audioChanged();
        w->deleteLater();
    });
}

void Telephony::callAudioChanged(const QString &, const QVariantMap &changed, const QStringList &)
{
    if (changed.contains(QStringLiteral("Speaker")))
        m_speaker = changed.value(QStringLiteral("Speaker")).toBool();
    if (changed.contains(QStringLiteral("Muted")))
        m_muted = changed.value(QStringLiteral("Muted")).toBool();
    if (changed.contains(QStringLiteral("Bluetooth")))
        m_bluetooth = changed.value(QStringLiteral("Bluetooth")).toBool();
    if (changed.contains(QStringLiteral("BluetoothAvailable")))
        m_bluetoothAvailable = changed.value(QStringLiteral("BluetoothAvailable")).toBool();
    emit audioChanged();
}

void Telephony::setSpeaker(bool on)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.mobarchy.CallAudio"),
        QStringLiteral("/org/mobarchy/CallAudio"), QStringLiteral("org.mobarchy.CallAudio"),
        QStringLiteral("SetSpeaker"));
    m << on;
    QDBusConnection::sessionBus().asyncCall(m);
}

void Telephony::setBluetooth(bool on)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.mobarchy.CallAudio"),
        QStringLiteral("/org/mobarchy/CallAudio"), QStringLiteral("org.mobarchy.CallAudio"),
        QStringLiteral("SetBluetooth"));
    m << on;
    QDBusConnection::sessionBus().asyncCall(m);
}

void Telephony::setMuted(bool on)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.mobarchy.CallAudio"),
        QStringLiteral("/org/mobarchy/CallAudio"), QStringLiteral("org.mobarchy.CallAudio"),
        QStringLiteral("SetMuted"));
    m << on;
    QDBusConnection::sessionBus().asyncCall(m);
}

void Telephony::serviceUp()
{
    findModems();
}

void Telephony::serviceDown()
{
    m_modems.clear();
    dropModem();
}

void Telephony::findModems()
{
    QDBusMessage m = QDBusMessage::createMethodCall(Service, QStringLiteral("/"), Manager,
                                                    QStringLiteral("GetModems"));
    auto *w = new QDBusPendingCallWatcher(bus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<OfonoObjectList> r = *w;
        if (!r.isError()) {
            const OfonoObjectList modems = r.value();
            for (const OfonoObject &o : modems)
                m_modems.insert(o.path.path(), o.properties);
            // the first for now; refreshSim moves to one with a SIM if this one has none
            // (a dual-SIM phone lists its empty slot first at times)
            if (!modems.isEmpty() && m_modem.isEmpty())
                useModem(modems.first().path.path(), modems.first().properties);
        }
        w->deleteLater();
    });
}

void Telephony::modemAdded(const QDBusObjectPath &path, const QVariantMap &properties)
{
    m_modems.insert(path.path(), properties);
    if (m_modem.isEmpty())
        useModem(path.path(), properties);
    else if (!m_simPresent)
        lookForSim();
}

void Telephony::lookForSim()
{
    for (auto it = m_modems.cbegin(); it != m_modems.cend(); ++it) {
        const QString path = it.key();
        if (path == m_modem)
            continue;
        QDBusMessage m = QDBusMessage::createMethodCall(Service, path, SimIface, QStringLiteral("GetProperties"));
        auto *w = new QDBusPendingCallWatcher(bus().asyncCall(m), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this, path](QDBusPendingCallWatcher *w) {
            QDBusPendingReply<QVariantMap> r = *w;
            if (!r.isError() && r.value().value(QStringLiteral("Present")).toBool() && !m_simPresent
                && m_modems.contains(path) && path != m_modem) {
                qCInfo(lcTel) << "the SIM is in" << path << ", not" << m_modem;
                const QVariantMap props = m_modems.value(path);
                dropModem();
                useModem(path, props);
            }
            w->deleteLater();
        });
    }
}

void Telephony::modemRemoved(const QDBusObjectPath &path)
{
    m_modems.remove(path.path());
    if (path.path() == m_modem)
        dropModem();
}

void Telephony::useModem(const QString &path, const QVariantMap &properties)
{
    qCInfo(lcTel) << "modem" << path;
    m_modem = path;
    m_online = properties.value(QStringLiteral("Online")).toBool();
    m_simChecks = 0;

    bus().connect(Service, m_modem, ModemIface, QStringLiteral("PropertyChanged"), this,
                  SLOT(modemPropertyChanged(QString, QDBusVariant)));
    bus().connect(Service, m_modem, SimIface, QStringLiteral("PropertyChanged"), this,
                  SLOT(simPropertyChanged(QString, QDBusVariant)));
    bus().connect(Service, m_modem, NetIface, QStringLiteral("PropertyChanged"), this,
                  SLOT(networkPropertyChanged(QString, QDBusVariant)));
    bus().connect(Service, m_modem, CallManagerIface, QStringLiteral("CallAdded"), this,
                  SLOT(callAdded(QDBusObjectPath, QVariantMap)));
    bus().connect(Service, m_modem, CallManagerIface, QStringLiteral("CallRemoved"), this,
                  SLOT(callRemoved(QDBusObjectPath)));
    bus().connect(Service, m_modem, MessageIface, QStringLiteral("IncomingMessage"), this,
                  SLOT(incomingMessage(QString, QVariantMap)));
    // (the contexts are objects of their own, below the modem: any path, then asked again)
    bus().connect(Service, QString(), ContextIface, QStringLiteral("PropertyChanged"), this,
                  SLOT(contextPropertyChanged(QString, QDBusVariant)));
    bus().connect(Service, m_modem, DataIface, QStringLiteral("ContextRemoved"), this, SLOT(refreshData()));

    watchInterfaces(asStringList(properties.value(QStringLiteral("Interfaces"))));
    emit changed();
    enforceRadio();  // the modem starts offline
}

void Telephony::dropModem()
{
    if (m_modem.isEmpty())
        return;
    bus().disconnect(Service, m_modem, QString(), QString(), this, nullptr);
    bus().disconnect(Service, QString(), ContextIface, QStringLiteral("PropertyChanged"), this, nullptr);
    const QList<QString> callPaths = m_callMap.keys();
    for (const QString &p : callPaths)
        bus().disconnect(Service, p, CallIface, QStringLiteral("PropertyChanged"), this, nullptr);
    m_modem.clear();
    m_interfaces.clear();
    m_online = m_simPresent = false;
    m_pinRequired = QStringLiteral("none");
    m_pinRetries = -1;
    m_operator.clear();
    m_registration = QStringLiteral("unregistered");
    m_signal = 0;
    m_dataActive = false;
    m_callMap.clear();
    m_ringing.clear();
    rebuildCalls();
    emit changed();
}

void Telephony::watchInterfaces(const QStringList &interfaces)
{
    m_interfaces = interfaces;
    if (interfaces.contains(SimIface))
        refreshSim();
    else if (!m_simPresent)
        checkSimLater();
    if (interfaces.contains(NetIface))
        refreshNetwork();
    if (interfaces.contains(CallManagerIface))
        refreshCalls();
    refreshData();
}

// ---- SIM ----

void Telephony::refreshSim()
{
    QDBusMessage m = QDBusMessage::createMethodCall(Service, m_modem, SimIface,
                                                    QStringLiteral("GetProperties"));
    auto *w = new QDBusPendingCallWatcher(bus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<QVariantMap> r = *w;
        if (!r.isError()) {
            const QVariantMap p = r.value();
            m_simPresent = p.value(QStringLiteral("Present")).toBool();
            m_pinRequired = p.value(QStringLiteral("PinRequired"), QStringLiteral("none")).toString();
            m_pinRetries = retriesFor(p.value(QStringLiteral("Retries")), m_pinRequired);
            emit changed();
        }
        if (!m_simPresent) {
            lookForSim();
            checkSimLater();
        }
        w->deleteLater();
    });
}

// oFono does not always say when a modem has read a card (no PropertyChanged for Present):
// just after boot, nor when one is put in later. So while there is none, ask again: this
// modem, and the others (lookForSim), every 5 s for the first minute and every 15 s after,
// or the SIM stays "No SIM" and its PIN is never asked for. Also when this modem has no SIM
// interface (an empty slot can lose it), or the question failed: on 2026-11-09 the shell
// followed the empty slot, stopped asking, and showed No SIM until restarted.
void Telephony::checkSimLater()
{
    if (m_simCheckPending)
        return;
    m_simCheckPending = true;
    QTimer::singleShot(m_simChecks++ < 12 ? 5000 : 15000, this, [this] {
        m_simCheckPending = false;
        if (m_simPresent)
            return;
        lookForSim();
        // The modem is asked what it has, not taken to be as it was last heard: its SIM
        // interface may have come without a word reaching here (told between the modem
        // being found and its signals being listened for). Taken at its last word, a modem
        // heard of without that interface was never asked for its SIM again: "No SIM" for
        // as long as the shell ran, with the card read and waiting for its PIN (2026-11-17,
        // after a restart of the phone).
        if (m_modem.isEmpty()) {
            checkSimLater();
            return;
        }
        const QString modem = m_modem;
        QDBusMessage m = QDBusMessage::createMethodCall(Service, modem, ModemIface, QStringLiteral("GetProperties"));
        auto *w = new QDBusPendingCallWatcher(bus().asyncCall(m), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this, modem](QDBusPendingCallWatcher *w) {
            w->deleteLater();
            QDBusPendingReply<QVariantMap> r = *w;
            if (modem != m_modem)       // (another modem since: its own asking goes on)
                return;
            if (r.isError()) {
                checkSimLater();
                return;
            }
            m_online = r.value().value(QStringLiteral("Online")).toBool();
            // (asks the SIM if it is there, and here again if it is not)
            watchInterfaces(asStringList(r.value().value(QStringLiteral("Interfaces"))));
            emit changed();
        });
    });
}

void Telephony::simPropertyChanged(const QString &name, const QDBusVariant &value)
{
    if (name == QLatin1String("Present")) {
        m_simPresent = value.variant().toBool();
        // (gone: the modem restarting, a card out. It may come back without a word: ask again)
        if (!m_simPresent) {
            QTimer::singleShot(0, this, &Telephony::lookForSim);
            m_simChecks = 0;
            checkSimLater();
        }
    }
    else if (name == QLatin1String("PinRequired"))
        m_pinRequired = value.variant().toString();
    else if (name == QLatin1String("Retries"))
        m_pinRetries = retriesFor(value.variant(), m_pinRequired);
    else
        return;
    emit changed();
}

void Telephony::enterPin(const QString &pin)
{
    if (m_modem.isEmpty())
        return;
    call(m_modem, SimIface, QStringLiteral("EnterPin"), {m_pinRequired, pin}, this, tr("Unlock SIM"));
}

void Telephony::resetPin(const QString &puk, const QString &newPin)
{
    if (m_modem.isEmpty())
        return;
    call(m_modem, SimIface, QStringLiteral("ResetPin"), {m_pinRequired, puk, newPin}, this, tr("Unlock SIM"));
}

// ---- network / radio ----

void Telephony::setRadio(bool on)
{
    if (on == m_radio)
        return;
    m_radio = on;
    emit changed();
    enforceRadio();
}

void Telephony::enforceRadio()
{
    if (!m_keeper || m_modem.isEmpty() || m_online == m_radio)
        return;
    qCInfo(lcTel) << "radio" << (m_radio ? "on" : "off");
    setOnline(m_radio);
    // the modem may be busy (just switched the other way): look again in a while, until it
    // is as wanted
    if (!m_radioCheck) {
        m_radioCheck = new QTimer(this);
        m_radioCheck->setSingleShot(true);
        m_radioCheck->setInterval(3000);
        connect(m_radioCheck, &QTimer::timeout, this, &Telephony::enforceRadio);
    }
    m_radioCheck->start();
}

void Telephony::setOnline(bool on)
{
    if (m_modem.isEmpty())
        return;
    call(m_modem, ModemIface, QStringLiteral("SetProperty"),
         {QStringLiteral("Online"), QVariant::fromValue(QDBusVariant(on))}, this, tr("Radio"));
}

void Telephony::modemPropertyChanged(const QString &name, const QDBusVariant &value)
{
    if (name == QLatin1String("Online")) {
        m_online = value.variant().toBool();
        QTimer::singleShot(1000, this, &Telephony::enforceRadio);
        if (!m_simPresent && m_interfaces.contains(SimIface))
            refreshSim();
    }
    else if (name == QLatin1String("Interfaces"))
        watchInterfaces(asStringList(value.variant()));
    else
        return;
    emit changed();
}

void Telephony::refreshNetwork()
{
    QDBusMessage m = QDBusMessage::createMethodCall(Service, m_modem, NetIface,
                                                    QStringLiteral("GetProperties"));
    auto *w = new QDBusPendingCallWatcher(bus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<QVariantMap> r = *w;
        if (!r.isError()) {
            const QVariantMap p = r.value();
            m_registration = p.value(QStringLiteral("Status"), m_registration).toString();
            if (m_registration == QLatin1String("registered") || m_registration == QLatin1String("roaming"))
                QTimer::singleShot(2000, this, &Telephony::resendUnsent);
            m_operator = p.value(QStringLiteral("Name")).toString();
            m_signal = p.value(QStringLiteral("Strength")).toInt();
            m_technology = p.value(QStringLiteral("Technology")).toString();
            emit changed();
        }
        w->deleteLater();
    });
}

void Telephony::networkPropertyChanged(const QString &name, const QDBusVariant &value)
{
    if (name == QLatin1String("Status")) {
        m_registration = value.variant().toString();
        if (m_registration == QLatin1String("registered") || m_registration == QLatin1String("roaming"))
            QTimer::singleShot(2000, this, &Telephony::resendUnsent);
    }
    else if (name == QLatin1String("Name"))
        m_operator = value.variant().toString();
    else if (name == QLatin1String("Strength"))
        m_signal = value.variant().toInt();
    else if (name == QLatin1String("Technology"))
        m_technology = value.variant().toString();
    else
        return;
    emit changed();
}

// ---- data ----

void Telephony::contextPropertyChanged(const QString &name, const QDBusVariant &)
{
    if (name == QLatin1String("Active"))
        refreshData();
}

void Telephony::refreshData()
{
    if (m_modem.isEmpty() || !m_interfaces.contains(DataIface)) {
        if (m_dataActive) {
            m_dataActive = false;
            emit changed();
        }
        return;
    }
    QDBusMessage m = QDBusMessage::createMethodCall(Service, m_modem, DataIface, QStringLiteral("GetContexts"));
    auto *w = new QDBusPendingCallWatcher(bus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage reply = w->reply();
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
            return;
        // a(oa{sv}): is an internet context active?
        bool active = false;
        const QDBusArgument arg = reply.arguments().constFirst().value<QDBusArgument>();
        arg.beginArray();
        while (!arg.atEnd()) {
            QDBusObjectPath path;
            QVariantMap props;
            arg.beginStructure();
            arg >> path >> props;
            arg.endStructure();
            if (props.value(QStringLiteral("Type")).toString() == QLatin1String("internet")
                && props.value(QStringLiteral("Active")).toBool())
                active = true;
        }
        arg.endArray();
        if (active != m_dataActive) {
            m_dataActive = active;
            emit changed();
        }
    });
}

// ---- calls ----

void Telephony::refreshCalls()
{
    QDBusMessage m = QDBusMessage::createMethodCall(Service, m_modem, CallManagerIface,
                                                    QStringLiteral("GetCalls"));
    auto *w = new QDBusPendingCallWatcher(bus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<OfonoObjectList> r = *w;
        if (!r.isError())
            for (const OfonoObject &o : r.value())
                callAdded(o.path, o.properties);
        w->deleteLater();
    });
}

void Telephony::callAdded(const QDBusObjectPath &path, const QVariantMap &properties)
{
    const QString p = path.path();
    const bool isNew = !m_callMap.contains(p);
    Call c = m_callMap.value(p);
    c.state = properties.value(QStringLiteral("State")).toString();
    if (isNew) {
        c.outgoing = c.state == QLatin1String("dialing") || c.state == QLatin1String("alerting");
        c.started = QDateTime::currentSecsSinceEpoch();
    }
    if (c.state == QLatin1String("active") && !c.answered)
        c.answered = QDateTime::currentSecsSinceEpoch();
    c.number = properties.value(QStringLiteral("LineIdentification")).toString();
    c.name = properties.value(QStringLiteral("Name")).toString();
    m_callMap.insert(p, c);
    if (isNew)
        bus().connect(Service, p, CallIface, QStringLiteral("PropertyChanged"), this,
                      SLOT(callPropertyChanged(QString, QDBusVariant, QDBusMessage)));
    if (c.state == QLatin1String("incoming") && !m_ringing.contains(p)) {
        m_ringing.insert(p);
        emit incomingCall(p, c.number);
    }
    rebuildCalls();
}

void Telephony::callRemoved(const QDBusObjectPath &path)
{
    const QString p = path.path();
    if (!m_callMap.contains(p))
        return;
    if (m_keeper)
        logCall(m_callMap.value(p));
    m_callMap.remove(p);
    bus().disconnect(Service, p, CallIface, QStringLiteral("PropertyChanged"), this, nullptr);
    m_ringing.remove(p);
    rebuildCalls();
}

// ofono sends (name, value) on the call's own path; Qt fills the trailing QDBusMessage, so
// message.path() tells us which call changed.
void Telephony::callPropertyChanged(const QString &name, const QDBusVariant &value,
                                    const QDBusMessage &message)
{
    auto it = m_callMap.find(message.path());
    if (it == m_callMap.end())
        return;
    if (name == QLatin1String("State")) {
        it->state = value.variant().toString();
        if (it->state == QLatin1String("active") && !it->answered)
            it->answered = QDateTime::currentSecsSinceEpoch();
        if (it->state == QLatin1String("incoming") && !m_ringing.contains(it.key())) {
            m_ringing.insert(it.key());
            emit incomingCall(it.key(), it->number);
        }
    } else if (name == QLatin1String("LineIdentification"))
        it->number = value.variant().toString();
    else if (name == QLatin1String("Name"))
        it->name = value.variant().toString();
    else
        return;
    rebuildCalls();
}

void Telephony::incomingMessage(const QString &text, const QVariantMap &info)
{
    const QString from = info.value(QStringLiteral("Sender")).toString();
    qCInfo(lcTel) << "SMS from" << from;
    if (m_keeper)
        storeMessage(from, text, true);
    else  // the shell's instance writes it; show it once that is done
        QTimer::singleShot(500, this, &Telephony::messagesChanged);
    emit messageReceived(from, text);
}

void Telephony::dial(const QString &number)
{
    qCInfo(lcTel) << "dial" << number << "on" << m_modem;
    if (m_modem.isEmpty() || number.isEmpty()) {
        emit failed(tr("Call"), m_modem.isEmpty() ? tr("no modem") : tr("no number"));
        return;
    }
    call(m_modem, CallManagerIface, QStringLiteral("Dial"), {number, QStringLiteral("")}, this, tr("Call"));
}

void Telephony::answer(const QString &path)
{
    call(path, CallIface, QStringLiteral("Answer"), {}, this, tr("Answer"));
}

void Telephony::hangup(const QString &path)
{
    call(path, CallIface, QStringLiteral("Hangup"), {}, this, tr("Hang up"));
}

void Telephony::hangupAll()
{
    if (!m_modem.isEmpty())
        call(m_modem, CallManagerIface, QStringLiteral("HangupAll"), {}, this, tr("Hang up"));
}

void Telephony::sendTones(const QString &tones)
{
    if (!m_modem.isEmpty())
        call(m_modem, CallManagerIface, QStringLiteral("SendTones"), {tones}, this, QString());
}

void Telephony::rebuildCalls()
{
    // active/held/dialing/alerting first, incoming next, then the rest
    QList<QString> paths = m_callMap.keys();
    std::sort(paths.begin(), paths.end());
    m_calls.clear();
    for (const QString &p : std::as_const(paths)) {
        const Call &c = m_callMap.value(p);
        const bool incoming = c.state == QLatin1String("incoming") || c.state == QLatin1String("waiting");
        const bool active = c.state == QLatin1String("active") || c.state == QLatin1String("held");
        m_calls.append(QVariantMap{{QStringLiteral("path"), p},
                                   {QStringLiteral("state"), c.state},
                                   {QStringLiteral("number"), c.number},
                                   {QStringLiteral("name"), c.name},
                                   {QStringLiteral("incoming"), incoming},
                                   {QStringLiteral("active"), active}});
    }
    emit callsChanged();
}

// ---- SMS storage (~/.local/share/mobarchy/messages.json), shared with the agent ----

void Telephony::sendMessage(const QString &to, const QString &text)
{
    qCInfo(lcTel) << "SMS to" << to << "on" << m_modem;
    if (to.isEmpty()) {
        emit failed(tr("Send message"), tr("no number"));
        return;
    }
    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    storeMessage(to, text, false, id, QStringLiteral("sending"));
    submitMessage(to, text, id);
}

void Telephony::submitMessage(const QString &to, const QString &text, const QString &id)
{
    if (m_modem.isEmpty() || !m_interfaces.contains(MessageIface)) {
        setMessageStatus(id, QStringLiteral("failed"));
        emit messageNotSent(to, text);
        return;
    }
    QDBusMessage m = QDBusMessage::createMethodCall(Service, m_modem, MessageIface, QStringLiteral("SendMessage"));
    m.setArguments({to, text});
    auto *w = new QDBusPendingCallWatcher(bus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, to, text, id](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<QDBusObjectPath> r = *w;
        if (r.isError()) {
            qCWarning(lcTel) << "SMS not sent:" << r.error().message();
            setMessageStatus(id, QStringLiteral("failed"));
            emit messageNotSent(to, text);
        } else {
            // oFono queues it: org.ofono.Message's State says when it went (or didn't)
            const QString path = r.value().path();
            m_sending.insert(path, id);
            bus().connect(Service, path, QStringLiteral("org.ofono.Message"), QStringLiteral("PropertyChanged"),
                          this, SLOT(messageStateChanged(QString,QDBusVariant,QDBusMessage)));
        }
        w->deleteLater();
    });
}

void Telephony::messageStateChanged(const QString &name, const QDBusVariant &value, const QDBusMessage &message)
{
    if (name != QLatin1String("State"))
        return;
    const QString path = message.path();
    const QString id = m_sending.value(path);
    const QString state = value.variant().toString();
    if (id.isEmpty() || (state != QLatin1String("sent") && state != QLatin1String("failed")))
        return;
    bus().disconnect(Service, path, QStringLiteral("org.ofono.Message"), QStringLiteral("PropertyChanged"),
                     this, SLOT(messageStateChanged(QString,QDBusVariant,QDBusMessage)));
    m_sending.remove(path);
    setMessageStatus(id, state);
    if (state == QLatin1String("failed")) {
        const QVariantMap all = threads();
        for (auto it = all.cbegin(); it != all.cend(); ++it)
            for (const QVariant &v : it.value().toList())
                if (v.toMap().value(QStringLiteral("id")).toString() == id)
                    emit messageNotSent(it.key(), v.toMap().value(QStringLiteral("text")).toString());
    }
}

// Once on a network: what didn't go is sent again (each at most 5 times), and what was still
// "sending" when the shell last stopped (a restart, the phone off) with it. The owner asked for
// both on 2026-11-09, after an SMS sent with no network went without a word.
void Telephony::resendUnsent()
{
    // (only the shell's own instance: an app's would send them a second time)
    if (!m_keeper || m_modem.isEmpty() || !m_interfaces.contains(MessageIface))
        return;
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const QVariantMap all = threads();
    for (auto it = all.cbegin(); it != all.cend(); ++it) {
        for (const QVariant &v : it.value().toList()) {
            const QVariantMap msg = v.toMap();
            const QString id = msg.value(QStringLiteral("id")).toString();
            const QString status = msg.value(QStringLiteral("status")).toString();
            // still "sending": left from before this shell, or long ago (an app that sent it
            // and closed before oFono said how it went)
            const bool stale = status == QLatin1String("sending") && !m_sending.values().contains(id)
                               && (!m_resentThisSession
                                   || now - msg.value(QStringLiteral("time")).toLongLong() > 300);
            // (an MMS is the MMS engine's to send and to try again: not sent as an SMS)
            if (id.isEmpty() || id.startsWith(QLatin1String("mms-"))
                || msg.value(QStringLiteral("incoming")).toBool()
                || (status != QLatin1String("failed") && !stale)
                || msg.value(QStringLiteral("tries"), 0).toInt() >= 5)
                continue;
            qCInfo(lcTel) << "sending again an SMS to" << it.key();
            setMessageStatus(id, QStringLiteral("sending"));
            submitMessage(it.key(), msg.value(QStringLiteral("text")).toString(), id);
        }
    }
    m_resentThisSession = true;
}

static QString callsPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
           + QStringLiteral("/mobarchy/calls.json");
}

void Telephony::logCall(const Call &c)
{
    QJsonArray log;
    QFile in(callsPath());
    if (in.open(QIODevice::ReadOnly))
        log = QJsonDocument::fromJson(in.readAll()).array();
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    log.prepend(QJsonObject{{QStringLiteral("number"), c.number},
                            {QStringLiteral("time"), c.started ? c.started : now},
                            {QStringLiteral("outgoing"), c.outgoing},
                            {QStringLiteral("answered"), c.answered != 0},
                            {QStringLiteral("seconds"), c.answered ? now - c.answered : 0}});
    while (log.size() > 200)
        log.removeLast();
    QDir().mkpath(QFileInfo(callsPath()).absolutePath());
    QSaveFile out(callsPath());
    if (out.open(QIODevice::WriteOnly)) {
        out.write(QJsonDocument(log).toJson(QJsonDocument::Compact));
        out.commit();
    }
}

QVariantList Telephony::recentCalls() const
{
    QFile in(callsPath());
    if (!in.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(in.readAll()).array().toVariantList();
}

QVariantMap Telephony::threads() const
{
    const QString path = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
                         + QStringLiteral("/mobarchy/messages.json");
    QFile in(path);
    if (!in.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(in.readAll()).object().toVariantMap();
}

void Telephony::storeMessage(const QString &number, const QString &text, bool incoming,
                             const QString &id, const QString &status)
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
                        + QStringLiteral("/mobarchy");
    QDir().mkpath(dir);
    const QString path = dir + QStringLiteral("/messages.json");
    QJsonObject root;
    QFile in(path);
    if (in.open(QIODevice::ReadOnly))
        root = QJsonDocument::fromJson(in.readAll()).object();
    // One thread per person however the number is written (+4791234567 from the network,
    // 91234567 as typed): numbers are the same thread when their last 8 digits are; the
    // thread keeps the fullest form (with the country code).
    QString key = number;
    const QString tail = digits(number).right(8);
    for (auto it = root.begin(); it != root.end(); ++it) {
        if (tail.size() == 8 && digits(it.key()).right(8) == tail) {
            key = it.key();
            break;
        }
    }
    QJsonArray thread = root.value(key).toArray();
    QJsonObject message{{QStringLiteral("text"), text},
                        {QStringLiteral("incoming"), incoming},
                        {QStringLiteral("time"), QDateTime::currentSecsSinceEpoch()}};
    if (!id.isEmpty()) {
        message[QStringLiteral("id")] = id;
        message[QStringLiteral("status")] = status;
    }
    thread.append(message);
    root.remove(key);
    const QString fullest = digits(number).size() > digits(key).size() ? number : key;
    root[fullest] = thread;
    QSaveFile out(path);
    if (out.open(QIODevice::WriteOnly)) {
        out.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
        out.commit();
    }
    emit messagesChanged();
}

bool Telephony::changeMessage(const QString &id, const std::function<void(QJsonObject &)> &change)
{
    const QString path = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
                         + QStringLiteral("/mobarchy/messages.json");
    QJsonObject root;
    QFile in(path);
    if (in.open(QIODevice::ReadOnly))
        root = QJsonDocument::fromJson(in.readAll()).object();
    in.close();
    bool found = false;
    for (auto it = root.begin(); it != root.end() && !found; ++it) {
        QJsonArray thread = it.value().toArray();
        for (int i = 0; i < thread.size(); i++) {
            QJsonObject m = thread.at(i).toObject();
            if (m.value(QStringLiteral("id")).toString() != id)
                continue;
            change(m);
            thread[i] = m;
            it.value() = thread;
            found = true;
            break;
        }
    }
    if (!found)
        return false;
    QSaveFile out(path);
    if (out.open(QIODevice::WriteOnly)) {
        out.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
        out.commit();
    }
    for (Telephony *t : std::as_const(s_all))
        emit t->messagesChanged();
    return true;
}

void Telephony::setMessageStatus(const QString &id, const QString &status)
{
    changeMessage(id, [&](QJsonObject &m) {
        m[QStringLiteral("status")] = status;
        if (status == QLatin1String("sending"))
            m[QStringLiteral("tries")] = m.value(QStringLiteral("tries")).toInt() + 1;
    });
}

// ---- MMS (ADR 0055): kept with the SMS, its files in mobarchy/mms/<id>/ ----

QString Telephony::mmsNotified(const QString &from, const QString &subject, const QString &location)
{
    // (the operator sends a notification again until the message is fetched: one record)
    const QString id = QStringLiteral("mms-") + QString::fromLatin1(
        QCryptographicHash::hash((from + location).toUtf8(), QCryptographicHash::Sha1).toHex().left(16));
    if (changeMessage(id, [](QJsonObject &) {}))
        return id;
    storeMessage(from, subject, true, id, QStringLiteral("receiving"));
    return id;
}

namespace {
const QString MmsEngine = QStringLiteral("org.nemomobile.MmsEngine");
// (an outgoing message's record with the engine is a number; with the messages, this and it)
const QString MmsOut = QStringLiteral("mms-out-");

struct MmsOutPart {
    QString file, contentType, contentId;
};
QDBusArgument &operator<<(QDBusArgument &a, const MmsOutPart &p)
{
    a.beginStructure();
    a << p.file << p.contentType << p.contentId;
    a.endStructure();
    return a;
}
const QDBusArgument &operator>>(const QDBusArgument &a, MmsOutPart &p)
{
    a.beginStructure();
    a >> p.file >> p.contentType >> p.contentId;
    a.endStructure();
    return a;
}

QString mmsDir(const QString &id)
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/mobarchy/mms/") + id;
}
} // namespace
Q_DECLARE_METATYPE(MmsOutPart)

void Telephony::sendPictures(const QString &to, const QString &text, const QStringList &files)
{
    qCInfo(lcTel) << "MMS to" << to << "with" << files.size() << "files";
    if (to.isEmpty() || files.isEmpty()) {
        emit failed(tr("Send message"), to.isEmpty() ? tr("no number") : tr("nothing to send"));
        return;
    }
    qDBusRegisterMetaType<MmsOutPart>();
    qDBusRegisterMetaType<QList<MmsOutPart>>();
    // (a number of its own for the engine, and not one used before: the time, to a tenth)
    const int rec = int((QDateTime::currentMSecsSinceEpoch() / 100) & 0x7fffffff);
    const QString id = MmsOut + QString::number(rec);
    const QString dir = mmsDir(id);
    QDir().mkpath(dir);
    QJsonArray attachments;
    QList<MmsOutPart> parts;
    QMimeDatabase mimes;
    int n = 0;
    for (const QString &file : files) {
        const QFileInfo info(file);
        // (kept beside the messages: the thread shows them when the original is gone; a
        // name of its own each, two pictures from two folders may share one)
        const QString kept = dir + QStringLiteral("/%1-").arg(++n) + info.fileName();
        if (!QFile::copy(file, kept)) {
            qCWarning(lcTel) << "MMS: could not read" << file;
            continue;
        }
        const QString type = mimes.mimeTypeForFile(kept).name();
        attachments.append(QJsonObject{{QStringLiteral("path"), kept}, {QStringLiteral("type"), type}});
        parts.append({kept, type, QString()});
    }
    if (parts.isEmpty()) {
        QDir(dir).removeRecursively();
        emit failed(tr("Send message"), tr("the files could not be read"));
        return;
    }
    if (!text.trimmed().isEmpty()) {
        QFile f(dir + QStringLiteral("/text.txt"));
        if (f.open(QIODevice::WriteOnly)) {
            f.write(text.toUtf8());
            f.close();
            parts.prepend({f.fileName(), QStringLiteral("text/plain;charset=utf-8"), QString()});
        }
    }
    storeMessage(to, text, false, id, QStringLiteral("sending"));
    changeMessage(id, [&](QJsonObject &m) { m[QStringLiteral("attachments")] = attachments; });

    QDBusMessage m = QDBusMessage::createMethodCall(MmsEngine, QStringLiteral("/"), MmsEngine, QStringLiteral("sendMessage"));
    m << rec << QString() << QStringList{to} << QStringList() << QStringList() << QString() << uint(0)
      << QVariant::fromValue(parts);
    auto *w = new QDBusPendingCallWatcher(bus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, to, text, id](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (w->isError()) {
            qCWarning(lcTel) << "MMS not sent:" << w->error().message();
            setMessageStatus(id, QStringLiteral("failed"));
            emit messageNotSent(to, text);
        }
    });
}

void Telephony::mmsSendState(const QString &rec, int state, const QString &details)
{
    // (1 too big even made smaller, 4 no room on the phone, 5 could not be sent, 6 refused)
    if (state == 1 || state >= 4) {
        qCWarning(lcTel) << "MMS" << rec << "not sent: state" << state << details;
        // (why, for the thread to say: what the engine found, or the operator's own words,
        // "2509:Invalid originator data")
        const QString why = state == 1 ? tr("it is too big for the operator, also made smaller")
                            : state == 4 ? tr("the phone has no room for it")
                            : state == 6 ? tr("the operator refused it") : tr("it did not get through");
        const QString said = details.section(u':', 1).trimmed().isEmpty() ? details.trimmed()
                                                                         : details.section(u':', 1).trimmed();
        changeMessage(MmsOut + rec, [&](QJsonObject &m) {
            m[QStringLiteral("status")] = QStringLiteral("failed");
            m[QStringLiteral("error")] = said.isEmpty() ? why : QStringLiteral("%1 (%2)").arg(why, said);
        });
    }
}

void Telephony::mmsSent(const QString &rec)
{
    setMessageStatus(MmsOut + rec, QStringLiteral("sent"));
}

QString Telephony::savePicture(const QString &path)
{
    const QFileInfo from(path);
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) + QStringLiteral("/Messages");
    if (!from.isFile() || !QDir().mkpath(dir))
        return {};
    // (its own name; one of that name there already, and not this picture: a number added)
    QString to = dir + u'/' + from.fileName();
    for (int n = 2; QFileInfo::exists(to); ++n) {
        if (QFileInfo(to).size() == from.size())
            return to;      // (kept before)
        to = dir + u'/' + from.completeBaseName() + QStringLiteral("-%1.").arg(n) + from.suffix();
    }
    return QFile::copy(path, to) ? to : QString();
}

void Telephony::mmsReceiveState(const QString &id, bool failed)
{
    changeMessage(id, [&](QJsonObject &m) {
        if (m.value(QStringLiteral("status")).toString() != QLatin1String("received"))
            m[QStringLiteral("status")] = failed ? QStringLiteral("failed") : QStringLiteral("receiving");
    });
}

void Telephony::mmsReceived(const QString &id, const QString &from, const QString &subject, uint date,
                            const QList<QPair<QString, QString>> &parts)
{
    // The engine's files are its own to clear away: copies, beside the messages.
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
                        + QStringLiteral("/mobarchy/mms/") + id;
    QDir().mkpath(dir);
    QStringList texts;
    QJsonArray attachments;
    if (!subject.isEmpty())
        texts << subject;
    for (const auto &[file, contentType] : parts) {
        const QString type = contentType.section(u';', 0, 0).trimmed().toLower();
        if (type == QLatin1String("application/smil"))      // the layout: not shown
            continue;
        if (type == QLatin1String("text/plain")) {
            QFile f(file);
            if (f.open(QIODevice::ReadOnly))
                texts << QString::fromUtf8(f.readAll()).trimmed();
            continue;
        }
        const QString kept = dir + u'/' + QFileInfo(file).fileName();
        QFile::remove(kept);
        if (!QFile::copy(file, kept)) {
            qCWarning(lcTel) << "MMS" << id << ": a part could not be kept:" << file;
            continue;
        }
        attachments.append(QJsonObject{{QStringLiteral("path"), kept}, {QStringLiteral("type"), type}});
    }
    texts.removeAll(QString());
    const QString text = texts.join(u'\n');
    const auto fill = [&](QJsonObject &m) {
        m[QStringLiteral("text")] = text;
        m[QStringLiteral("status")] = QStringLiteral("received");
        m[QStringLiteral("attachments")] = attachments;
        if (date)
            m[QStringLiteral("time")] = qint64(date);
    };
    if (!changeMessage(id, fill)) {     // (no notification seen for it: stored now)
        storeMessage(from, text, true, id, QStringLiteral("received"));
        changeMessage(id, fill);
    }
    for (Telephony *t : std::as_const(s_all))
        emit t->messageReceived(from, !text.isEmpty() ? text
                                : attachments.size() == 1 ? tr("A picture") : tr("%n pictures", nullptr, attachments.size()));
}

