#include "zerotier.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>

namespace {
const QString Helper = QStringLiteral("/usr/lib/mobarchy-zerotier/helper");
}

ZeroTier::ZeroTier(QObject *parent)
    : QObject(parent)
{
    m_helper = QFile::exists(Helper);
    m_watch.setInterval(5000);
    connect(&m_watch, &QTimer::timeout, this, &ZeroTier::refresh);
    refresh();
}

void ZeroTier::setWatching(bool on)
{
    if (on == m_watch.isActive())
        return;
    if (on) {
        m_watch.start();
        refresh();
    } else {
        m_watch.stop();
    }
    emit watchingChanged();
}

void ZeroTier::run(const QString &command)
{
    if (!m_helper)
        return;
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p](int code) {
        const QJsonObject o = QJsonDocument::fromJson(p->readAllStandardOutput().trimmed()).object();
        p->deleteLater();
        m_busy = false;
        if (code != 0 || o.contains(QStringLiteral("error")))
            m_error = o.value(QStringLiteral("error")).toString(tr("ZeroTier did not answer."));
        else
            m_error.clear();
        if (o.contains(QStringLiteral("installed"))) {
            m_available = o.value(QStringLiteral("installed")).toBool();
            m_on = o.value(QStringLiteral("on")).toBool();
            const QJsonObject first = o.value(QStringLiteral("networks")).toArray().first().toObject();
            QStringList parts;
            for (const auto key : {QLatin1String("name"), QLatin1String("address")})
                if (const QString v = first.value(key).toString(); !v.isEmpty())
                    parts << v;
            m_network = parts.join(QStringLiteral(" · "));
        }
        emit changed();
    });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        p->deleteLater();
        m_busy = false;
        emit changed();
    });
    p->start(QStringLiteral("sudo"), {QStringLiteral("-n"), Helper, command});
}

void ZeroTier::refresh()
{
    if (!m_busy)
        run(QStringLiteral("status"));
}

void ZeroTier::setOn(bool on)
{
    if (m_busy)
        return;
    m_busy = true;
    emit changed();
    run(on ? QStringLiteral("on") : QStringLiteral("off"));
}
