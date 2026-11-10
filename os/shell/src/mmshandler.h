// MMS (ADR 0055): who the MMS engine hands what it got, on the system bus
// (org.nemomobile.MmsHandler, Jolla's interface). The engine takes oFono's notifications,
// fetches and sends through the operator's MMS centre, and tells this: a message is on its
// way, how that goes, and what was in it (files). Telephony keeps it with the SMS.
#pragma once

#include <QDBusAbstractAdaptor>
#include <QDBusArgument>
#include <QList>
#include <QStringList>

class Telephony;

struct MmsPart {
    QString file;         // where the engine put it
    QString contentType;  // "image/jpeg", "text/plain;charset=utf-8", "application/smil"
    QString contentId;
};
using MmsPartList = QList<MmsPart>;
Q_DECLARE_METATYPE(MmsPart)

QDBusArgument &operator<<(QDBusArgument &a, const MmsPart &p);
const QDBusArgument &operator>>(const QDBusArgument &a, MmsPart &p);

class MmsHandler : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.nemomobile.MmsHandler")

public:
    explicit MmsHandler(Telephony *telephony);
    // Takes the name on the system bus; false if it can't (not allowed, or taken).
    bool registerOnBus();

public slots:
    // A notification came: the record's id to have it fetched at once ("" would leave it).
    QString messageNotification(const QString &imsi, const QString &from, const QString &subject,
                                uint expiry, const QByteArray &data, const QString &location);
    void messageReceiveStateChanged(const QString &recId, int state);
    void messageReceived(const QString &recId, const QString &mmsId, const QString &from,
                         const QStringList &to, const QStringList &cc, const QString &subject,
                         uint date, int priority, const QString &cls, bool readReport,
                         const MmsPartList &parts);
    void messageSendStateChanged(const QString &recId, int state, const QString &details);
    void messageSent(const QString &recId, const QString &mmsId);
    void readReportSendStatus(const QString &recId, int status);
    void deliveryReport(const QString &imsi, const QString &mmsId, const QString &recipient, int status);
    void readReport(const QString &imsi, const QString &mmsId, const QString &recipient, int status);

private:
    Telephony *m_telephony;
};
