#include "mmshandler.h"

#include "telephony.h"

#include <QDBusConnection>
#include <QDBusMetaType>
#include <QLoggingCategory>

Q_LOGGING_CATEGORY(lcMms, "mobarchy.mms")

namespace {
const QString Name = QStringLiteral("org.nemomobile.MmsHandler");

// "+4791234567/TYPE=PLMN" as MMS writes an address: the number
QString number(QString address)
{
    const qsizetype slash = address.indexOf(u'/');
    return slash < 0 ? address : address.left(slash);
}
}  // namespace

QDBusArgument &operator<<(QDBusArgument &a, const MmsPart &p)
{
    a.beginStructure();
    a << p.file << p.contentType << p.contentId;
    a.endStructure();
    return a;
}

const QDBusArgument &operator>>(const QDBusArgument &a, MmsPart &p)
{
    a.beginStructure();
    a >> p.file >> p.contentType >> p.contentId;
    a.endStructure();
    return a;
}

MmsHandler::MmsHandler(Telephony *telephony)
    : QDBusAbstractAdaptor(telephony), m_telephony(telephony)
{
    qDBusRegisterMetaType<MmsPart>();
    qDBusRegisterMetaType<MmsPartList>();
}

bool MmsHandler::registerOnBus()
{
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.registerObject(QStringLiteral("/"), m_telephony)) {
        qCWarning(lcMms) << "the handler's object could not be put on the bus";
        return false;
    }
    if (!bus.registerService(Name)) {
        qCInfo(lcMms) << "no MMS:" << Name << "could not be taken (no MMS engine installed, or another handler)";
        bus.unregisterObject(QStringLiteral("/"));
        return false;
    }
    return true;
}

QString MmsHandler::messageNotification(const QString &, const QString &from, const QString &subject,
                                        uint, const QByteArray &, const QString &location)
{
    qCInfo(lcMms) << "MMS on its way from" << number(from);
    return m_telephony->mmsNotified(number(from), subject, location);
}

void MmsHandler::messageReceiveStateChanged(const QString &recId, int state)
{
    // 0 receiving, 1 deferred (tried again by the engine), 2 no space, 3 decoding,
    // 4 could not be fetched, 5 could not be read
    qCInfo(lcMms) << "MMS" << recId << "receive state" << state;
    m_telephony->mmsReceiveState(recId, state == 2 || state == 4 || state == 5);
}

void MmsHandler::messageReceived(const QString &recId, const QString &, const QString &from,
                                 const QStringList &, const QStringList &, const QString &subject,
                                 uint date, int, const QString &, bool, const MmsPartList &parts)
{
    qCInfo(lcMms) << "MMS" << recId << "received from" << number(from) << "with" << parts.size() << "parts";
    QList<QPair<QString, QString>> files;
    for (const MmsPart &p : parts)
        files.append({p.file, p.contentType});
    m_telephony->mmsReceived(recId, number(from), subject, date, files);
}

void MmsHandler::messageSendStateChanged(const QString &recId, int state, const QString &details)
{
    // 0 encoding, 1 too big, 2 sending, 3 deferred (tried again by the engine), 4 no space,
    // 5 could not be sent, 6 refused by the operator
    qCInfo(lcMms) << "MMS" << recId << "send state" << state << details;
    m_telephony->mmsSendState(recId, state, details);
}

void MmsHandler::messageSent(const QString &recId, const QString &)
{
    qCInfo(lcMms) << "MMS" << recId << "sent";
    m_telephony->mmsSent(recId);
}

void MmsHandler::readReportSendStatus(const QString &, int) {}
void MmsHandler::deliveryReport(const QString &, const QString &, const QString &, int) {}
void MmsHandler::readReport(const QString &, const QString &, const QString &, int) {}
