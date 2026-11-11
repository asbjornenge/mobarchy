#include "fileportal.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QUrl>

namespace {
const QString Service = QStringLiteral("org.freedesktop.portal.Desktop");
const QString Path = QStringLiteral("/org/freedesktop/portal/desktop");
const QString RequestIface = QStringLiteral("org.freedesktop.portal.Request");

// The portal's filters, a(sa(us)): one here, of what the page takes.
struct FilterRule {
    uint kind;      // 0: a file name pattern, 1: a MIME type
    QString what;
};
struct Filter {
    QString name;
    QList<FilterRule> rules;
};

QDBusArgument &operator<<(QDBusArgument &a, const FilterRule &r)
{
    a.beginStructure();
    a << r.kind << r.what;
    a.endStructure();
    return a;
}
const QDBusArgument &operator>>(const QDBusArgument &a, FilterRule &r)
{
    a.beginStructure();
    a >> r.kind >> r.what;
    a.endStructure();
    return a;
}
QDBusArgument &operator<<(QDBusArgument &a, const Filter &f)
{
    a.beginStructure();
    a << f.name << f.rules;
    a.endStructure();
    return a;
}
const QDBusArgument &operator>>(const QDBusArgument &a, Filter &f)
{
    a.beginStructure();
    a >> f.name >> f.rules;
    a.endStructure();
    return a;
}
} // namespace
Q_DECLARE_METATYPE(FilterRule)
Q_DECLARE_METATYPE(Filter)

FilePortal::FilePortal(QObject *parent)
    : QObject(parent)
{
    qDBusRegisterMetaType<FilterRule>();
    qDBusRegisterMetaType<QList<FilterRule>>();
    qDBusRegisterMetaType<Filter>();
    qDBusRegisterMetaType<QList<Filter>>();
}

bool FilePortal::open(const QString &title, bool multiple, bool directory, const QStringList &accepted)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!m_request.isEmpty()) {     // (one left unanswered: let go of)
        bus.disconnect(Service, m_request, RequestIface, QStringLiteral("Response"), this,
                       SLOT(onResponse(uint, QVariantMap)));
        m_request.clear();
    }
    // The answer comes as a signal from the request's object, whose path is known before
    // it is made (the sender's name and a token of ours): listened for first.
    const QString token = QStringLiteral("mobarchy%1").arg(++m_serial);
    QString sender = bus.baseService().mid(1);
    sender.replace(u'.', u'_');
    const QString request = QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(sender, token);
    if (!bus.connect(Service, request, RequestIface, QStringLiteral("Response"), this,
                     SLOT(onResponse(uint, QVariantMap))))
        return false;

    QVariantMap options{{QStringLiteral("handle_token"), token},
                        {QStringLiteral("multiple"), multiple},
                        {QStringLiteral("directory"), directory}};
    Filter filter{tr("What the page takes"), {}};
    for (const QString &a : accepted) {
        const QString what = a.trimmed();
        if (what.startsWith(u'.'))
            filter.rules.append({0, u'*' + what});
        else if (what.contains(u'/'))
            filter.rules.append({1, what});
    }
    if (!filter.rules.isEmpty())
        options.insert(QStringLiteral("filters"), QVariant::fromValue(QList<Filter>{filter}));

    QDBusMessage call = QDBusMessage::createMethodCall(Service, Path, QStringLiteral("org.freedesktop.portal.FileChooser"),
                                                       QStringLiteral("OpenFile"));
    call << QString() << title << options;
    const QDBusMessage reply = bus.call(call, QDBus::Block, 5000);
    if (reply.type() != QDBusMessage::ReplyMessage) {
        bus.disconnect(Service, request, RequestIface, QStringLiteral("Response"), this,
                       SLOT(onResponse(uint, QVariantMap)));
        return false;
    }
    m_request = request;
    return true;
}

void FilePortal::onResponse(uint response, const QVariantMap &results)
{
    QDBusConnection::sessionBus().disconnect(Service, m_request, RequestIface, QStringLiteral("Response"), this,
                                             SLOT(onResponse(uint, QVariantMap)));
    m_request.clear();
    QStringList paths;
    if (response == 0) {
        for (const QString &uri : results.value(QStringLiteral("uris")).toStringList())
            paths << QUrl(uri).toLocalFile();
    }
    if (paths.isEmpty())
        emit cancelled();
    else
        emit chosen(paths);
}
