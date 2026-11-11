#include "filechooser.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDir>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QUrl>

Q_LOGGING_CATEGORY(lcFiles, "mobarchy.filechooser")

namespace {
const QString ServiceName = QStringLiteral("org.freedesktop.impl.portal.desktop.mobarchy");
const QString ObjectPath = QStringLiteral("/org/freedesktop/portal/desktop");

// A file name as the portal sends it: bytes, ended by a zero.
QString fromBytes(const QVariant &v)
{
    QByteArray bytes = v.toByteArray();
    if (const qsizetype end = bytes.indexOf('\0'); end >= 0)
        bytes.truncate(end);
    return QString::fromUtf8(bytes);
}

// The portal's filters, a(sa(us)): [(name, [(0, glob) | (1, mime type)])].
struct Filter {
    QStringList globs, mimes;
};

QList<Filter> filters(const QVariant &v)
{
    QList<Filter> all;
    if (!v.canConvert<QDBusArgument>())
        return all;
    const QDBusArgument arg = v.value<QDBusArgument>();
    arg.beginArray();
    while (!arg.atEnd()) {
        Filter f;
        QString name;
        arg.beginStructure();
        arg >> name;
        arg.beginArray();
        while (!arg.atEnd()) {
            uint kind;
            QString what;
            arg.beginStructure();
            arg >> kind >> what;
            arg.endStructure();
            (kind == 0 ? f.globs : f.mimes) << what;
        }
        arg.endArray();
        arg.endStructure();
        all << f;
    }
    arg.endArray();
    return all;
}

bool pictureGlob(const QString &glob)
{
    static const QStringList Ext = {QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("png"),
                                    QStringLiteral("gif"), QStringLiteral("webp"), QStringLiteral("heic"),
                                    QStringLiteral("avif"), QStringLiteral("bmp"), QStringLiteral("mp4"),
                                    QStringLiteral("webm"), QStringLiteral("mov"), QStringLiteral("mkv")};
    return glob.startsWith(QLatin1String("*.")) && Ext.contains(glob.mid(2).toLower());
}

// (its Close: the app gave up on the request)
class RequestObject : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.Request")
public:
    RequestObject(FileChooser *chooser, const QString &handle)
        : QObject(chooser), m_chooser(chooser), m_handle(handle) {}
public slots:
    Q_SCRIPTABLE void Close() { m_chooser->closeRequest(m_handle); }
private:
    FileChooser *m_chooser;
    QString m_handle;
};
} // namespace

FileChooser::FileChooser(QObject *parent)
    : QObject(parent)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.registerObject(ObjectPath, this, QDBusConnection::ExportScriptableSlots)
        || !bus.registerService(ServiceName))
        qCWarning(lcFiles) << "the file chooser could not be put on the bus: apps get another's";
}

const FileChooser::Request &FileChooser::current() const
{
    return m_queue.isEmpty() ? m_none : m_queue.constFirst();
}

void FileChooser::ask(Request request, const QDBusObjectPath &handle, const QVariantMap &options)
{
    request.handle = handle.path();
    request.multiple = options.value(QStringLiteral("multiple")).toBool();
    request.directory = options.value(QStringLiteral("directory")).toBool();
    request.folder = fromBytes(options.value(QStringLiteral("current_folder")));
    // what is asked for: the filter the app starts on, or all of them
    QList<Filter> asked = filters(options.value(QStringLiteral("filters")));
    bool any = asked.isEmpty();
    bool pictures = !asked.isEmpty();
    for (const Filter &f : std::as_const(asked)) {
        for (const QString &m : f.mimes) {
            pictures &= m.startsWith(QLatin1String("image/")) || m.startsWith(QLatin1String("video/"));
            any = true;     // (a type, not a name: no pattern says it)
        }
        for (const QString &g : f.globs) {
            pictures &= pictureGlob(g);
            if (g == QLatin1String("*") || g == QLatin1String("*.*"))
                any = true;
            request.patterns << g;
        }
        if (f.mimes.isEmpty() && f.globs.isEmpty())
            pictures = false;
    }
    if (any)
        request.patterns.clear();
    request.pictures = pictures && !request.saving && !request.directory;
    request.message.setDelayedReply(true);
    QDBusConnection::sessionBus().registerObject(request.handle, new RequestObject(this, request.handle),
                                                 QDBusConnection::ExportScriptableSlots);
    qCInfo(lcFiles) << (request.saving ? "save" : request.directory ? "folder" : "open") << request.title
                    << "multiple" << request.multiple << "pictures" << request.pictures;
    m_queue.append(request);
    if (m_queue.size() == 1)
        emit changed();
}

void FileChooser::OpenFile(const QDBusObjectPath &handle, const QString &, const QString &, const QString &title,
                           const QVariantMap &options, const QDBusMessage &message)
{
    Request r;
    r.message = message;
    r.title = title;
    ask(r, handle, options);
}

void FileChooser::SaveFile(const QDBusObjectPath &handle, const QString &, const QString &, const QString &title,
                           const QVariantMap &options, const QDBusMessage &message)
{
    Request r;
    r.message = message;
    r.title = title;
    r.saving = true;
    QString name = options.value(QStringLiteral("current_name")).toString();
    if (name.isEmpty())
        name = QFileInfo(fromBytes(options.value(QStringLiteral("current_file")))).fileName();
    r.names << name;
    ask(r, handle, options);
}

void FileChooser::SaveFiles(const QDBusObjectPath &handle, const QString &, const QString &, const QString &title,
                            const QVariantMap &options, const QDBusMessage &message)
{
    Request r;
    r.message = message;
    r.title = title;
    r.saving = true;
    const QVariant files = options.value(QStringLiteral("files"));
    if (files.canConvert<QDBusArgument>()) {
        const QDBusArgument arg = files.value<QDBusArgument>();
        arg.beginArray();
        while (!arg.atEnd()) {
            QByteArray name;
            arg >> name;
            r.names << fromBytes(name);
        }
        arg.endArray();
    }
    r.directory = true;     // (several files: the folder they go in is what is chosen)
    ask(r, handle, options);
    m_queue.last().directory = true;
}

void FileChooser::answer(uint response, const QStringList &paths)
{
    if (m_queue.isEmpty())
        return;
    const Request r = m_queue.takeFirst();
    QDBusConnection::sessionBus().unregisterObject(r.handle);
    QStringList uris;
    for (const QString &p : paths)
        uris << QUrl::fromLocalFile(p).toString(QUrl::FullyEncoded);
    QVariantMap results;
    if (response == 0)
        results.insert(QStringLiteral("uris"), uris);
    QDBusConnection::sessionBus().send(r.message.createReply({response, results}));
    emit changed();
}

void FileChooser::choose(const QStringList &paths)
{
    if (paths.isEmpty())
        cancel();
    else
        answer(0, paths);
}

void FileChooser::saveIn(const QString &folder, const QString &name)
{
    if (m_queue.isEmpty() || folder.isEmpty())
        return;
    QStringList paths;
    const QStringList names = !name.isEmpty() ? QStringList{name} : current().names;
    for (const QString &n : names)
        paths << QDir(folder).filePath(QFileInfo(n).fileName());
    if (paths.isEmpty())
        paths << folder;
    answer(0, paths);
}

void FileChooser::cancel()
{
    answer(1, {});
}

void FileChooser::closeRequest(const QString &handle)
{
    for (qsizetype i = 0; i < m_queue.size(); i++) {
        if (m_queue.at(i).handle != handle)
            continue;
        if (i == 0) {
            answer(2, {});
        } else {
            const Request r = m_queue.takeAt(i);
            QDBusConnection::sessionBus().unregisterObject(r.handle);
            QDBusConnection::sessionBus().send(r.message.createReply({uint(2), QVariantMap()}));
        }
        return;
    }
}

#include "filechooser.moc"
