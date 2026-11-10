#include "systemstatus.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <linux/netlink.h>
#include <sys/socket.h>
#include <unistd.h>

namespace {

QString readLine(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromLatin1(f.readLine()).trimmed() : QString();
}

}  // namespace

SystemStatus::SystemStatus(QObject *parent)
    : QObject(parent)
{
    const QDir supplies(QStringLiteral("/sys/class/power_supply"));
    for (const QString &name : supplies.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString type = readLine(supplies.filePath(name + QStringLiteral("/type")));
        if (type == u"Battery" && m_batteryDir.isEmpty())
            m_batteryDir = supplies.filePath(name);
        // (not a USB-C port controller's own supply for its partner, tcpm-source-psy-*:
        // online with any partner, a keyboard too)
        else if ((type == u"USB" || type == u"Mains" || type == u"Wireless")
                 && !name.startsWith(u"tcpm-source"))
            m_chargerDirs << supplies.filePath(name);
    }
    const QDir nets(QStringLiteral("/sys/class/net"));
    for (const QString &name : nets.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (QFile::exists(nets.filePath(name + QStringLiteral("/wireless"))))
            m_wifiIfaces << name;
    }
    m_iw = new QProcess(this);
    connect(m_iw, &QProcess::finished, this, [this] {
        // "\tsignal:  \t-68 dBm"; in managed mode the only station is the access point
        const QString out = QString::fromLatin1(m_iw->readAllStandardOutput());
        static const QRegularExpression signal(QStringLiteral("signal:\\s*(-?\\d+)"));
        const QRegularExpressionMatch m = signal.match(out);
        setWifiStrength(m.hasMatch() && m_wifiConnected ? strengthFromDbm(m.captured(1).toDouble())
                                                        : (m_wifiConnected ? -1 : 0));
    });
    connect(m_iw, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
        setWifiStrength(m_wifiConnected ? -1 : 0);
    });
    m_iwLink = new QProcess(this);
    connect(m_iwLink, &QProcess::finished, this, [this] {
        // "Connected to cc:f4:... (on wlan0)\n\tSSID: home\n..."
        static const QRegularExpression ssid(QStringLiteral("^\\s*SSID: (.*)$"),
                                             QRegularExpression::MultilineOption);
        const QRegularExpressionMatch m = ssid.match(QString::fromUtf8(m_iwLink->readAllStandardOutput()));
        const QString name = m_wifiConnected && m.hasMatch() ? m.captured(1).trimmed() : QString();
        if (name != m_wifiName) {
            m_wifiName = name;
            emit changed();
        }
    });
    // (the file is put in place whole, by a rename: its directory is what changes)
    QDir().mkpath(QStringLiteral("/run/mobarchy"));
    m_connectivity.addPath(QStringLiteral("/run/mobarchy"));
    connect(&m_connectivity, &QFileSystemWatcher::directoryChanged, this, &SystemStatus::readConnectivity);
    readConnectivity();
    m_poll.setInterval(10000);
    connect(&m_poll, &QTimer::timeout, this, &SystemStatus::refresh);
    m_poll.start();

    // The kernel's device events: a charger plugged in or out (power_supply). Followed
    // while active only, as the poll (a read of the battery while asleep woke the phone);
    // the screen coming on refreshes anyway.
    m_settle.setSingleShot(true);
    m_settle.setInterval(300);
    connect(&m_settle, &QTimer::timeout, this, [this] { if (m_active) refresh(); });
    m_uevents = socket(AF_NETLINK, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, NETLINK_KOBJECT_UEVENT);
    sockaddr_nl addr = {};
    addr.nl_family = AF_NETLINK;
    addr.nl_groups = 1;     // the kernel's own events
    if (m_uevents >= 0 && bind(m_uevents, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == 0) {
        m_ueventNotifier = new QSocketNotifier(m_uevents, QSocketNotifier::Read, this);
        connect(m_ueventNotifier, &QSocketNotifier::activated, this, &SystemStatus::readUevents);
    } else if (m_uevents >= 0) {
        close(m_uevents);
        m_uevents = -1;
    }
    refresh();
}

SystemStatus::~SystemStatus()
{
    if (m_uevents >= 0)
        close(m_uevents);
}

void SystemStatus::readUevents()
{
    char buf[8192];
    bool power = false;
    for (;;) {
        const ssize_t n = recv(m_uevents, buf, sizeof(buf) - 1, 0);
        if (n <= 0)
            break;
        buf[n] = 0;
        // "change@/devices/.../power_supply/usb\0ACTION=change\0...SUBSYSTEM=power_supply\0"
        for (ssize_t i = 0; i < n; i += qstrlen(buf + i) + 1)
            if (qstrcmp(buf + i, "SUBSYSTEM=power_supply") == 0)
                power = true;
    }
    if (power)
        m_settle.start();
}

void SystemStatus::setActive(bool active)
{
    if (active == m_active)
        return;
    m_active = active;
    emit activeChanged();
    if (active) {
        refresh();
        m_poll.start();
    } else {
        m_poll.stop();
    }
}

void SystemStatus::refresh()
{
    int battery = -1;
    bool charging = false;
    if (!m_batteryDir.isEmpty()) {
        bool ok;
        battery = readLine(m_batteryDir + QStringLiteral("/capacity")).toInt(&ok);
        if (!ok)
            battery = -1;
        const QString status = readLine(m_batteryDir + QStringLiteral("/status"));
        charging = status == u"Charging" || status == u"Full";
    }
    // (a charger plugged in counts at once: the battery says "Charging" only once the
    // charger has agreed on a power level with it, which with USB PD takes a while)
    for (const QString &dir : std::as_const(m_chargerDirs))
        if (readLine(dir + QStringLiteral("/online")) == u"1")
            charging = true;

    bool connected = false;
    int strength = 0;
    const auto up = std::find_if(m_wifiIfaces.cbegin(), m_wifiIfaces.cend(), [](const QString &i) {
        return readLine(QStringLiteral("/sys/class/net/%1/operstate").arg(i)) == u"up";
    });
    m_wifiIface = up != m_wifiIfaces.cend() ? *up : QString();
    if (!m_wifiIface.isEmpty()) {
        connected = true;
        strength = m_wifiStrength;
        // /proc/net/wireless: "wlan0: 0000   54.  -56.  -256 ...": link, level (dBm), noise
        bool found = false;
        QFile f(QStringLiteral("/proc/net/wireless"));
        if (f.open(QIODevice::ReadOnly)) {
            for (const QByteArray &line : f.readAll().split('\n')) {
                const QList<QByteArray> fields = line.simplified().split(' ');
                if (fields.size() >= 4 && fields[0] == m_wifiIface.toLatin1() + ':') {
                    strength = strengthFromDbm(QByteArray(fields[3]).replace('.', "").toDouble());
                    found = true;
                }
            }
        }
        // The SSID only changes with a new connection (which takes the link down first).
        if (m_wifiName.isEmpty() && m_iwLink->state() == QProcess::NotRunning)
            m_iwLink->start(QStringLiteral("iw"), {QStringLiteral("dev"), m_wifiIface, QStringLiteral("link")});
        if (!found && m_iw->state() == QProcess::NotRunning)
            m_iw->start(QStringLiteral("iw"), {QStringLiteral("dev"), m_wifiIface,
                                               QStringLiteral("station"), QStringLiteral("dump")});
    }

    if (battery != m_battery || charging != m_charging || connected != m_wifiConnected
        || strength != m_wifiStrength) {
        m_battery = battery;
        m_charging = charging;
        m_wifiConnected = connected;
        m_wifiStrength = strength;
        if (!connected)
            m_wifiName.clear();
        emit changed();
    }
}

void SystemStatus::readConnectivity()
{
    QString via;
    bool wifiDead = false, mobileDead = false;
    QFile f(QStringLiteral("/run/mobarchy/connectivity.json"));
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonObject state = QJsonDocument::fromJson(f.readAll()).object();
        const QJsonObject links = state.value(QLatin1String("links")).toObject();
        via = links.value(state.value(QLatin1String("via")).toString()).toObject().value(QLatin1String("kind")).toString();
        for (const QJsonValue &v : links) {
            const QJsonObject link = v.toObject();
            const QString s = link.value(QLatin1String("state")).toString();
            const bool dead = s == u"none" || s == u"portal";
            wifiDead |= dead && link.value(QLatin1String("kind")).toString() == u"wifi";
            mobileDead |= dead && link.value(QLatin1String("kind")).toString() == u"mobile";
        }
    }
    if (via != m_internetVia || wifiDead != m_wifiDead || mobileDead != m_mobileDead) {
        m_internetVia = via;
        m_wifiDead = wifiDead;
        m_mobileDead = mobileDead;
        emit changed();
    }
}

int SystemStatus::strengthFromDbm(double dbm)
{
    return dbm >= -55 ? 4 : dbm >= -65 ? 3 : dbm >= -75 ? 2 : 1;
}

void SystemStatus::setWifiStrength(int strength)
{
    if (strength != m_wifiStrength) {
        m_wifiStrength = strength;
        emit changed();
    }
}
