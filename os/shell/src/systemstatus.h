// Battery and wifi state for the status bar, read from sysfs and procfs (generic Linux
// interfaces, no device-specific paths). Drivers that leave the signal level out of
// /proc/net/wireless (bcmdhd) get it from `iw station dump`, which asks nl80211.
// Charging is a charger plugged in (a USB, mains or wireless supply online), as a phone
// shows it, or the battery saying so; the kernel's power_supply events (uevents) are
// followed, so a charger put in shows at once and not at the next poll.
#pragma once

#include <QFileSystemWatcher>
#include <QObject>
#include <QProcess>
#include <QSocketNotifier>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

class SystemStatus : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(int battery READ battery NOTIFY changed)            // percent, -1 if none
    Q_PROPERTY(bool charging READ charging NOTIFY changed)
    Q_PROPERTY(bool wifiConnected READ wifiConnected NOTIFY changed)
    Q_PROPERTY(int wifiStrength READ wifiStrength NOTIFY changed)  // 0..4, -1 unknown
    Q_PROPERTY(QString wifiName READ wifiName NOTIFY changed)      // SSID
    // What mobarchy-connectivity found by trying (ADR 0053; /run/mobarchy/connectivity.json):
    // the kind of link the internet goes over ("wifi", "mobile", "other"; "" when none works
    // or nothing is known), and the links that are up but carry nothing (or sit behind a
    // portal).
    Q_PROPERTY(QString internetVia READ internetVia NOTIFY changed)
    Q_PROPERTY(bool wifiDead READ wifiDead NOTIFY changed)
    Q_PROPERTY(bool mobileDead READ mobileDead NOTIFY changed)
    // Followed (every 10 s) only while active: the screen on. A read of the battery takes
    // the charger driver's wakeup source on comet, and Wi-Fi's link is asked through iw:
    // done while asleep may be, they woke the phone again.
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)

public:
    explicit SystemStatus(QObject *parent = nullptr);
    ~SystemStatus() override;

    int battery() const { return m_battery; }
    bool charging() const { return m_charging; }
    bool wifiConnected() const { return m_wifiConnected; }
    int wifiStrength() const { return m_wifiStrength; }
    QString wifiName() const { return m_wifiName; }
    QString internetVia() const { return m_internetVia; }
    bool wifiDead() const { return m_wifiDead; }
    bool mobileDead() const { return m_mobileDead; }

    Q_INVOKABLE void refresh();
    bool active() const { return m_active; }
    void setActive(bool active);

signals:
    void activeChanged();
    void changed();

private:
    void setWifiStrength(int strength);
    static int strengthFromDbm(double dbm);

    void readUevents();
    void readConnectivity();

    QTimer m_poll;
    QTimer m_settle;               // power_supply events come in bursts: one refresh
    int m_uevents = -1;            // NETLINK_KOBJECT_UEVENT socket
    QSocketNotifier *m_ueventNotifier = nullptr;
    QStringList m_chargerDirs;     // USB, mains and wireless supplies
    bool m_active = true;
    QProcess *m_iw = nullptr;      // station dump: signal
    QProcess *m_iwLink = nullptr;  // link: SSID
    QString m_batteryDir;
    QStringList m_wifiIfaces;  // e.g. wlan0, but also p2p and NAN interfaces
    QString m_wifiIface;       // the one that is up
    int m_battery = -1;
    bool m_charging = false;
    bool m_wifiConnected = false;
    int m_wifiStrength = 0;
    QString m_wifiName;
    QFileSystemWatcher m_connectivity;
    QString m_internetVia;
    bool m_wifiDead = false;
    bool m_mobileDead = false;
};
