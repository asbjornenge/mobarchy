#include "appfreezer.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

AppFreezer *AppFreezer::s_instance = nullptr;

namespace {

const QString Slice = QStringLiteral("/app.slice/");
constexpr qint64 AwakeAfterScreensMs = 5000;

QStringList keepList()
{
    QStringList out;
    for (const QString &path : {QStringLiteral("/usr/share/mobarchy/keep-running"),
                                QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)
                                    + QStringLiteral("/mobarchy/keep-running")}) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly))
            continue;
        for (const QByteArray &line : f.readAll().split('\n')) {
            const QString id = QString::fromUtf8(line).section(u'#', 0, 0).trimmed();
            if (!id.isEmpty())
                out << id;
        }
    }
    return out;
}

// every app unit there is: its cgroup directory
QStringList appUnits()
{
    QFile self(QStringLiteral("/proc/self/cgroup"));
    if (!self.open(QIODevice::ReadOnly))
        return {};
    // "0::/user.slice/user-1000.slice/user@1000.service/session.slice/mobarchy-shell.service"
    QString manager = QString::fromUtf8(self.readAll()).trimmed().section(QStringLiteral("::"), 1);
    const int at = manager.indexOf(QStringLiteral(".service/"));
    if (at < 0)
        return {};
    const QString dir = QStringLiteral("/sys/fs/cgroup") + manager.left(at + 8) + QStringLiteral("/app.slice");
    QStringList out;
    for (const QString &name : QDir(dir).entryList({QStringLiteral("app-*.scope")}, QDir::Dirs))
        out << dir + u'/' + name;
    return out;
}

}

AppFreezer::AppFreezer(QObject *parent)
    : QObject(parent)
{
    s_instance = this;
    m_keep = keepList();
    // (left frozen by a shell that died: nothing would thaw them)
    thawAll();
    m_soon.setSingleShot(true);
    m_soon.setInterval(250);
    connect(&m_soon, &QTimer::timeout, this, &AppFreezer::look);
    m_tick.setInterval(5000);
    connect(&m_tick, &QTimer::timeout, this, &AppFreezer::look);
    m_tick.start();
    connect(&m_hyprland, &Hyprland::windowsChanged, &m_soon, qOverload<>(&QTimer::start));
    // The screens changed (folded, unfolded): every app is thawed, and nothing frozen for a
    // while, so that each hears of it as it happens. Frozen, an app heard of a screen gone
    // only when it was thawed, its windows still on it: Chromium crashed in its Wayland code
    // there, at three folds in two days (2026-11-17/18).
    connect(&m_hyprland, &Hyprland::monitorsChanged, this, [this] {
        m_awakeUntil = QDateTime::currentMSecsSinceEpoch() + AwakeAfterScreensMs;
        if (!m_frozen.isEmpty())
            thawAll();
        m_unseenSince.clear();
    });
    connect(this, &AppFreezer::settingsChanged, &m_soon, qOverload<>(&QTimer::start));
    connect(&m_pactl, &QProcess::finished, this, [this] {
        // who plays or records: "application.process.id" of the streams that aren't corked
        // (two lists, each a JSON array on a line of its own)
        QSet<int> pids;
        for (const QByteArray &line : m_pactl.readAllStandardOutput().split('\n')) {
            for (const QJsonValue v : QJsonDocument::fromJson(line).array()) {
                const QJsonObject stream = v.toObject();
                if (!stream.value(QStringLiteral("corked")).toBool())
                    pids << stream.value(QStringLiteral("properties")).toObject()
                                .value(QStringLiteral("application.process.id")).toString().toInt();
            }
        }
        decide(pids);
    });
    connect(&m_pactl, &QProcess::errorOccurred, this, [this] { decide({}); });
}

AppFreezer::~AppFreezer()
{
    thawAll();
    if (s_instance == this)
        s_instance = nullptr;
}

QString AppFreezer::unitOf(int pid)
{
    QFile f(QStringLiteral("/proc/%1/cgroup").arg(pid));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QString path = QString::fromUtf8(f.readAll()).trimmed().section(QStringLiteral("::"), 1);
    const int at = path.indexOf(Slice);
    if (at < 0)
        return {};
    // (the unit itself, not a cgroup an app made inside it)
    const QString unit = path.mid(at + Slice.size()).section(u'/', 0, 0);
    if (!unit.startsWith(QLatin1String("app-")) || !unit.endsWith(QLatin1String(".scope")))
        return {};
    return QStringLiteral("/sys/fs/cgroup") + path.left(at + Slice.size()) + unit;
}

bool AppFreezer::setFrozen(const QString &dir, bool frozen)
{
    QFile f(dir + QStringLiteral("/cgroup.freeze"));
    if (!f.open(QIODevice::WriteOnly))
        return false;
    return f.write(frozen ? "1" : "0") == 1;
}

void AppFreezer::thawAll()
{
    for (const QString &dir : appUnits())
        setFrozen(dir, false);
    if (!m_frozen.isEmpty()) {
        m_frozen.clear();
        emit frozenChanged();
    }
    m_unseenSince.clear();
}

void AppFreezer::thawFor(const QString &appId)
{
    if (!s_instance || appId.isEmpty())
        return;
    bool any = false;
    for (const QString &dir : std::as_const(s_instance->m_frozen)) {
        if (dir.contains(appId, Qt::CaseInsensitive)) {
            setFrozen(dir, false);
            s_instance->m_unseenSince.remove(dir);
            any = true;
        }
    }
    if (any) {
        s_instance->m_frozen.removeIf([&](const QString &dir) { return dir.contains(appId, Qt::CaseInsensitive); });
        emit s_instance->frozenChanged();
    }
}

void AppFreezer::thawProgram(const QString &program)
{
    const QString name = QFileInfo(program).fileName();
    if (!s_instance || name.isEmpty())
        return;
    QStringList thawed;
    for (const QString &dir : std::as_const(s_instance->m_frozen)) {
        QFile procs(dir + QStringLiteral("/cgroup.procs"));
        if (!procs.open(QIODevice::ReadOnly))
            continue;
        for (const QByteArray &pid : procs.readAll().split('\n')) {
            if (pid.trimmed().isEmpty())
                continue;
            // (what it runs, whatever it was started as: a wrapper script's name is the
            // program's own here, /usr/bin/chromium and /usr/lib/chromium/chromium)
            const QString exe = QFile::symLinkTarget(QStringLiteral("/proc/%1/exe").arg(QString::fromLatin1(pid.trimmed())));
            if (QFileInfo(exe).fileName() == name) {
                thawed << dir;
                break;
            }
        }
    }
    if (thawed.isEmpty())
        return;
    for (const QString &dir : std::as_const(thawed)) {
        setFrozen(dir, false);
        s_instance->m_unseenSince.remove(dir);
    }
    s_instance->m_frozen.removeIf([&](const QString &dir) { return thawed.contains(dir); });
    emit s_instance->frozenChanged();
}

bool AppFreezer::kept(const QString &unit, const QStringList &classes) const
{
    for (const QString &id : m_keep) {
        if (unit.contains(id, Qt::CaseInsensitive))
            return true;
        for (const QString &c : classes)
            if (c.contains(id, Qt::CaseInsensitive))
                return true;
    }
    return false;
}

void AppFreezer::look()
{
    if (!m_enabled) {
        if (!m_frozen.isEmpty())
            thawAll();
        return;
    }
    if (m_pactl.state() != QProcess::NotRunning)
        return;
    // what plays, and what records (a call in an app)
    m_pactl.start(QStringLiteral("sh"), {QStringLiteral("-c"),
        QStringLiteral("pactl -f json list sink-inputs; echo; pactl -f json list source-outputs")});
}

void AppFreezer::decide(const QSet<int> &soundPids)
{
    const QVariantList clients = m_hyprland.query(QStringLiteral("clients")).toList();
    const QVariantList monitors = m_hyprland.query(QStringLiteral("monitors")).toList();
    if (clients.isEmpty() && monitors.isEmpty())
        return;         // (no compositor to ask: leave things as they are)
    QSet<int> shownWorkspaces;
    if (m_screenOn) {
        for (const QVariant &m : monitors) {
            const QVariantMap monitor = m.toMap();
            if (!monitor.value(QStringLiteral("disabled")).toBool())
                shownWorkspaces << monitor.value(QStringLiteral("activeWorkspace")).toMap()
                                       .value(QStringLiteral("id")).toInt();
        }
    }
    QSet<QString> shown;
    QHash<QString, QStringList> classes;
    for (const QVariant &c : clients) {
        const QVariantMap client = c.toMap();
        const QString unit = unitOf(client.value(QStringLiteral("pid")).toInt());
        if (unit.isEmpty())
            continue;
        classes[unit] << client.value(QStringLiteral("class")).toString();
        if (shownWorkspaces.contains(client.value(QStringLiteral("workspace")).toMap()
                                         .value(QStringLiteral("id")).toInt()))
            shown << unit;
    }
    QSet<QString> sounding;
    for (int pid : soundPids) {
        const QString unit = unitOf(pid);
        if (!unit.isEmpty())
            sounding << unit;
    }

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QStringList units = appUnits();
    if (now < m_awakeUntil) {           // (the screens just changed: see the constructor)
        m_unseenSince.clear();
        return;
    }
    QSet<QString> frozen;
    for (const QString &unit : units) {
        const bool awake = shown.contains(unit) || sounding.contains(unit)
                           || kept(unit, classes.value(unit))
                           // (no window: a helper, or an app still starting: left alone)
                           || !classes.contains(unit);
        if (awake) {
            m_unseenSince.remove(unit);
            if (m_frozen.contains(unit))
                setFrozen(unit, false);
            continue;
        }
        if (!m_unseenSince.contains(unit))
            m_unseenSince.insert(unit, now);
        if (now - m_unseenSince.value(unit) >= m_grace * 1000LL) {
            if (m_frozen.contains(unit) || setFrozen(unit, true))
                frozen << unit;
        }
    }
    for (auto it = m_unseenSince.begin(); it != m_unseenSince.end();)
        it = units.contains(it.key()) ? std::next(it) : m_unseenSince.erase(it);
    if (frozen != m_frozen) {
        m_frozen = frozen;
        emit frozenChanged();
    }
}
