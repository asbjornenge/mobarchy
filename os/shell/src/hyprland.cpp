#include "hyprland.h"

#include <QJsonDocument>

Hyprland::Hyprland(QObject *parent)
    : QObject(parent)
{
    m_retry.setInterval(2000);
    m_retry.setSingleShot(true);
    connect(&m_retry, &QTimer::timeout, this, &Hyprland::listen);
    connect(&m_events, &QLocalSocket::readyRead, this, [this] {
        m_pending += m_events.readAll();
        qsizetype end;
        while ((end = m_pending.indexOf('\n')) >= 0) {
            const QByteArray line = m_pending.left(end);
            m_pending.remove(0, end + 1);
            if (line.startsWith("fullscreen>>"))
                emit fullscreenEvent();
            else if (line.startsWith("activewindowv2>>") || line.startsWith("workspacev2>>")
                     || line.startsWith("openwindow>>") || line.startsWith("closewindow>>")
                     || line.startsWith("movewindowv2>>") || line.startsWith("focusedmonv2>>"))
                emit windowsChanged();
            else if (line.startsWith("monitoraddedv2>>") || line.startsWith("monitorremovedv2>>")) {
                emit monitorsChanged();
                emit windowsChanged();
            }
            else if (line.startsWith("mobarchytouch>>"))
                emit touched();
            else if (line.startsWith("mobarchyhold>>")) {
                const QList<QByteArray> parts = line.mid(14).split(',');
                if (parts.size() == 3)
                    emit held(QString::fromUtf8(parts.at(0)), parts.at(1).toInt(), parts.at(2).toInt());
            }
        }
    });
    // (Hyprland restarted, or not up yet: again in a moment)
    connect(&m_events, &QLocalSocket::disconnected, &m_retry, qOverload<>(&QTimer::start));
    connect(&m_events, &QLocalSocket::errorOccurred, &m_retry, qOverload<>(&QTimer::start));
    listen();
}

QString Hyprland::socketPath(const QString &name) const
{
    const QString signature = qEnvironmentVariable("HYPRLAND_INSTANCE_SIGNATURE");
    if (signature.isEmpty())
        return {};
    return qEnvironmentVariable("XDG_RUNTIME_DIR") + QStringLiteral("/hypr/") + signature + QLatin1Char('/') + name;
}

void Hyprland::listen()
{
    const QString path = socketPath(QStringLiteral(".socket2.sock"));
    if (path.isEmpty())
        return;
    m_pending.clear();
    m_events.abort();
    m_events.connectToServer(path);
}

QByteArray Hyprland::request(const QByteArray &command)
{
    const QString path = socketPath(QStringLiteral(".socket.sock"));
    if (path.isEmpty())
        return {};
    // (short and local: answered at once; waited for, as hyprctl does)
    QLocalSocket socket;
    socket.connectToServer(path);
    if (!socket.waitForConnected(200))
        return {};
    socket.write(command);
    socket.waitForBytesWritten(200);
    QByteArray answer;
    while (socket.waitForReadyRead(300))
        answer += socket.readAll();
    return answer;
}

QString Hyprland::dispatch(const QString &args)
{
    const QString answer = QString::fromUtf8(request("dispatch " + args.toUtf8())).trimmed();
    if (!answer.contains(QLatin1String("hl.dispatch")))
        return answer;
    // Hyprland 0.57 reads Lua here. The shell uses one dispatcher: "fullscreenstate <internal> <client>".
    const QStringList parts = args.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (parts.size() != 3 || parts.at(0) != QLatin1String("fullscreenstate"))
        return answer;
    const QString lua = QStringLiteral("hl.dispatch(hl.dsp.window.fullscreen_state({internal=%1,client=%2}))")
                            .arg(parts.at(1), parts.at(2));
    return QString::fromUtf8(request("eval " + lua.toUtf8())).trimmed();
}

QVariant Hyprland::query(const QString &what)
{
    const QByteArray answer = request("j/" + what.toUtf8());
    if (answer.isEmpty())
        return {};
    return QJsonDocument::fromJson(answer).toVariant();
}
