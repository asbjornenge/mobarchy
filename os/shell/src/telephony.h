// Telephony through ofono on the system bus (org.ofono): the first modem (/ril_0), its SIM
// (presence, PIN), network registration (operator, signal), calls and SMS (ADR 0031). ofono
// drives the modem through the Android container's rild (ADR 0014); the shell is a client,
// the same D-Bus-client shape as Bluetooth (BlueZ).
//
// Incoming SMS are kept by the shell in ~/.local/share/mobarchy/messages.json (threads by
// number), so the agent can read and write them too (the alarms' pattern, ADR 0028).
#pragma once

#include <functional>

#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>


class Telephony : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    // ofono runs and there is a modem.
    Q_PROPERTY(bool available READ available NOTIFY changed)
    // the modem's radio is on (set once the SIM is unlocked)
    Q_PROPERTY(bool online READ online NOTIFY changed)
    Q_PROPERTY(bool simPresent READ simPresent NOTIFY changed)
    // "none" (unlocked or no lock), "pin", "puk", "pin2", "puk2", ... : what the SIM wants
    Q_PROPERTY(QString pinRequired READ pinRequired NOTIFY changed)
    // how many tries are left for pinRequired before it locks to the next level (-1: unknown)
    Q_PROPERTY(int pinRetries READ pinRetries NOTIFY changed)
    Q_PROPERTY(QString operatorName READ operatorName NOTIFY changed)
    // "unregistered", "registered", "searching", "denied", "unknown", "roaming"
    Q_PROPERTY(QString registration READ registration NOTIFY changed)
    Q_PROPERTY(int signalStrength READ signalStrength NOTIFY changed)  // 0..100
    // "nr" (5G), "lte" (4G), "umts"/"hspa" (3G), "gsm"/"edge" (2G), "" (unknown)
    Q_PROPERTY(QString technology READ technology NOTIFY changed)
    // the internet over the modem is up (its internet context active: mobarchy-mobile-data,
    // ADR 0036)
    Q_PROPERTY(bool dataActive READ dataActive NOTIFY changed)
    // this instance keeps incoming SMS in messages.json (the shell's; the apps' are false,
    // so a message is stored once however many are running)
    Q_PROPERTY(bool keeper MEMBER m_keeper)
    // whether the shell wants the mobile radio on (off in flight mode, or when the owner turns
    // the mobile network off): the keeper keeps the modem's Online at that, also when the
    // modem comes up (it starts offline) or oFono restarts
    Q_PROPERTY(bool radio READ radio WRITE setRadio NOTIFY changed)
    // the device's call audio (org.mobarchy.CallAudio on the session bus, when the device
    // has it): the loudspeaker instead of the earpiece, the microphone muted, the call on a
    // Bluetooth device (a car, headphones) when one is connected, or back on the phone
    Q_PROPERTY(bool callAudio READ callAudio NOTIFY audioChanged)
    Q_PROPERTY(bool speaker READ speaker NOTIFY audioChanged)
    Q_PROPERTY(bool muted READ muted NOTIFY audioChanged)
    Q_PROPERTY(bool bluetooth READ bluetooth NOTIFY audioChanged)
    Q_PROPERTY(bool bluetoothAvailable READ bluetoothAvailable NOTIFY audioChanged)
    // the calls now: [{path, state, number, name, incoming, active}], newest last
    Q_PROPERTY(QVariantList calls READ calls NOTIFY callsChanged)

public:
    explicit Telephony(QObject *parent = nullptr);

    bool available() const { return !m_modem.isEmpty(); }
    bool online() const { return m_online; }
    bool simPresent() const { return m_simPresent; }
    QString pinRequired() const { return m_pinRequired; }
    int pinRetries() const { return m_pinRetries; }
    QString operatorName() const { return m_operator; }
    QString registration() const { return m_registration; }
    int signalStrength() const { return m_signal; }
    QString technology() const { return m_technology; }
    bool dataActive() const { return m_dataActive; }
    bool radio() const { return m_radio; }
    void setRadio(bool on);
    bool callAudio() const { return m_callAudio; }
    bool speaker() const { return m_speaker; }
    bool muted() const { return m_muted; }
    bool bluetooth() const { return m_bluetooth; }
    bool bluetoothAvailable() const { return m_bluetoothAvailable; }
    Q_INVOKABLE void setSpeaker(bool on);
    Q_INVOKABLE void setMuted(bool on);
    Q_INVOKABLE void setBluetooth(bool on);
    QVariantList calls() const { return m_calls; }

    // unlock the SIM: type is pinRequired ("pin"/"puk"/...); for a PUK, newPin is set too
    Q_INVOKABLE void enterPin(const QString &pin);
    Q_INVOKABLE void resetPin(const QString &puk, const QString &newPin);
    // turn the radio on/off (flight mode leaves the SIM but drops the radio)
    Q_INVOKABLE void setOnline(bool on);

    Q_INVOKABLE void dial(const QString &number);
    Q_INVOKABLE void answer(const QString &path);
    Q_INVOKABLE void hangup(const QString &path);
    Q_INVOKABLE void hangupAll();
    Q_INVOKABLE void sendTones(const QString &tones);  // DTMF while in a call

    Q_INVOKABLE void sendMessage(const QString &to, const QString &text);
    // A message with pictures (or other files) to send: an MMS (ADR 0055). The files are
    // copied beside the messages; the MMS engine makes them small enough and sends.
    Q_INVOKABLE void sendPictures(const QString &to, const QString &text, const QStringList &files);
    // A picture that came (or went) with a message, kept among the owner's pictures
    // (Pictures/Messages): the path it got, "" if it could not be kept.
    Q_INVOKABLE QString savePicture(const QString &path);
    // the SMS threads: { number: [{text, incoming, time, id, status}] } (from messages.json,
    // ADR 0031). An outgoing one has an id and a status: "sending", "sent" or "failed"; the
    // failed (and those still sending when the shell stopped) are sent again once the phone
    // is on a network.
    Q_INVOKABLE QVariantMap threads() const;
    // the calls made and taken, newest first: [{number, time (epoch s), outgoing, answered,
    // seconds}] (calls.json, kept by the shell's instance)
    Q_INVOKABLE QVariantList recentCalls() const;

    // MMS (ADR 0055), from the MMS engine through MmsHandler: a message is on its way (the
    // id it is kept under), could not be fetched, or is here with its parts (file, type).
    QString mmsNotified(const QString &from, const QString &subject, const QString &location);
    void mmsReceiveState(const QString &id, bool failed);
    // (the engine's word on a message being sent: its record number)
    void mmsSendState(const QString &rec, int state, const QString &details);
    void mmsSent(const QString &rec);
    void mmsReceived(const QString &id, const QString &from, const QString &subject, uint date,
                     const QList<QPair<QString, QString>> &parts);

signals:
    void changed();
    void callsChanged();
    void messagesChanged();
    void audioChanged();
    // a call is ringing (the Phone app / lock screen shows it, rings; the alarm's pattern)
    void incomingCall(const QString &path, const QString &number);
    void messageReceived(const QString &from, const QString &text);
    void failed(const QString &what, const QString &reason);
    // an SMS didn't go (it is sent again on a network): for a notification
    void messageNotSent(const QString &to, const QString &text);

private slots:
    void modemAdded(const QDBusObjectPath &path, const QVariantMap &properties);
    void modemRemoved(const QDBusObjectPath &path);
    void modemPropertyChanged(const QString &name, const QDBusVariant &value);
    void simPropertyChanged(const QString &name, const QDBusVariant &value);
    void networkPropertyChanged(const QString &name, const QDBusVariant &value);
    void contextPropertyChanged(const QString &name, const QDBusVariant &value);
    void refreshData();
    void callAdded(const QDBusObjectPath &path, const QVariantMap &properties);
    void callRemoved(const QDBusObjectPath &path);
    void callPropertyChanged(const QString &name, const QDBusVariant &value, const QDBusMessage &message);
    void incomingMessage(const QString &text, const QVariantMap &info);
    void messageStateChanged(const QString &name, const QDBusVariant &value, const QDBusMessage &message);
    void serviceUp();
    void serviceDown();
    void callAudioChanged(const QString &iface, const QVariantMap &changed, const QStringList &);
    void readCallAudio();

private:
    void findModems();
    void useModem(const QString &path, const QVariantMap &properties);
    void dropModem();
    void watchInterfaces(const QStringList &interfaces);
    void refreshSim();
    void refreshNetwork();
    void refreshCalls();
    void rebuildCalls();
    void storeMessage(const QString &number, const QString &text, bool incoming,
                      const QString &id = QString(), const QString &status = QString());
    void setMessageStatus(const QString &id, const QString &status);
    // One stored message changed in place; false if there is none with that id.
    bool changeMessage(const QString &id, const std::function<void(QJsonObject &)> &change);
    static QList<Telephony *> s_all;       // every instance: all show what one stored
    void submitMessage(const QString &to, const QString &text, const QString &id);
    void resendUnsent();
    QHash<QString, QString> m_sending;     // oFono's message path -> our message id
    bool m_resentThisSession = false;      // "sending" left from before this shell: failed

    QString m_modem;                 // the active modem's object path ("/ril_0")
    QHash<QString, QVariantMap> m_modems;  // every modem oFono has: path -> properties
    void lookForSim();               // the active modem has no SIM: use one that has
    void checkSimLater();            // ask again in a while, while there is no SIM
    QStringList m_interfaces;        // the modem's ofono interfaces now
    bool m_online = false;
    bool m_simPresent = false;
    int m_simChecks = 0;             // asked again while the modem has not read the SIM
    bool m_simCheckPending = false;
    QString m_pinRequired = QStringLiteral("none");
    int m_pinRetries = -1;
    QString m_operator;
    QString m_registration = QStringLiteral("unregistered");
    int m_signal = 0;
    bool m_dataActive = false;
    QString m_technology;
    bool m_keeper = false;
    bool m_radio = true;
    void enforceRadio();
    QTimer *m_radioCheck = nullptr;
    bool m_callAudio = false, m_speaker = false, m_muted = false;
    bool m_bluetooth = false, m_bluetoothAvailable = false;
    struct Call {
        QString state, number, name;
        bool outgoing = false;   // its first state was dialing/alerting
        qint64 started = 0;      // epoch s
        qint64 answered = 0;     // epoch s it became active, 0 if never
    };
    void logCall(const Call &c);
    QHash<QString, Call> m_callMap;  // path -> call
    QVariantList m_calls;
    QSet<QString> m_ringing;         // paths we've already announced as incoming
};
