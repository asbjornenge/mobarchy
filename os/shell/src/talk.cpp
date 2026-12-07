#include "talk.h"

#include "agent.h"

#include <QDBusConnection>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QTimer>

Talk::Talk(QObject *parent)
    : QObject(parent)
{
    // its messages (e.g. each turn's timing) to the shell's log, the journal
    m_proc.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    connect(&m_proc, &QProcess::readyReadStandardOutput, this, &Talk::readEvents);
    m_serve.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    connect(&m_serve, &QProcess::readyReadStandardOutput, this, &Talk::readServe);
    // The phone's agent kept warm from the start (`live serve`), not per conversation: a
    // conversation's first request waited ~12 s for it. Again if it ends (later and later).
    connect(&m_serve, &QProcess::finished, this, [this] {
        m_serveReady = false;
        m_serveFailures = qMin(m_serveFailures + 1, 6);
        QTimer::singleShot(5000 * m_serveFailures, this, [this] {
            if (m_serve.state() == QProcess::NotRunning && liveReady())
                toServe(QJsonObject{{QStringLiteral("context"), true}});
        });
    });
    QTimer::singleShot(15000, this, [this] {    // (after the shell's own start)
        if (liveReady() && m_serve.state() == QProcess::NotRunning)
            toServe(QJsonObject{{QStringLiteral("context"), true}});
    });
    // (Say, for a reminder: org.mobarchy.Frigg on the shell's name)
    QDBusConnection::sessionBus().registerObject(QStringLiteral("/org/mobarchy/Frigg"),
                                                 QStringLiteral("org.mobarchy.Frigg"), this,
                                                 QDBusConnection::ExportScriptableInvokables);
    connect(&m_proc, &QProcess::stateChanged, this, [this] {
        if (!active() && m_state != QLatin1String("idle")) {
            m_state = QStringLiteral("idle");
            emit stateChanged();
        }
        emit activeChanged();
    });
    // Waiting for the phrase is meant to go on: if it ends by itself, it starts again (later
    // and later if it keeps failing).
    connect(&m_proc, &QProcess::finished, this, [this](int code) {
        const bool stopped = m_stopping;
        m_stopping = false;
        if (m_startNext) {     // (opened again while the last one was closing)
            m_startNext = false;
            m_state = QStringLiteral("starting");
            emit stateChanged();
            launch();
            return;
        }
        if (stopped)
            code = 0;
        if (m_procEnroll) {
            m_procEnroll = false;
            emit enrollChanged();
        }
        if (m_enrollNext) {
            m_enrollNext = false;
            launch(true);
            return;
        }
        if (!m_wake || m_liveOn)     // (a live conversation: the phrase waits again after it)
            return;
        m_failures = code == 0 ? 0 : m_failures + 1;
        if (m_failures > 5)
            return;
        QTimer::singleShot(code == 0 ? 0 : 2000 * m_failures, this, [this] {
            if (m_wake && !active())
                launch();
        });
    });
    connect(&m_proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            m_error = tr("Frigg could not start (%1)").arg(m_proc.errorString());
        else if (e == QProcess::Crashed && !m_stopping)
            m_error = tr("Frigg stopped unexpectedly");
        else
            return;     // (ended as told, or a write to one that was ending)
        emit textChanged();
    });
}

Talk::~Talk()
{
    if (active()) {
        send("stop");
        if (!m_proc.waitForFinished(2000))
            m_proc.kill();
    }
}

void Talk::start()
{
    m_heard.clear();
    m_said.clear();
    m_doing.clear();
    m_error.clear();
    m_usingScreen = false;
    emit textChanged();
    if (active() && m_stopping) {   // (closed and opened again quickly: once it has ended)
        m_startNext = true;
        m_state = QStringLiteral("starting");
        emit stateChanged();
        return;
    }
    if (active()) {
        if (m_state == QLatin1String("waiting"))
            send("wake");
        return;
    }
    m_state = QStringLiteral("starting");
    emit stateChanged();
    launch();
}

bool Talk::liveReady() const
{
    return QFile::exists(QDir::homePath() + QStringLiteral("/.config/mobarchy/frigg-elevenlabs.json"));
}

void Talk::startLive()
{
    if (!liveReady() || m_procEnroll) {
        start();
        return;
    }
    if (m_liveOn)
        return;
    m_heard.clear();
    m_said.clear();
    m_doing.clear();
    m_error.clear();
    m_usingScreen = false;
    emit textChanged();
    // (the phrase's listener would hear the conversation, and may wake in it: it ends, and
    // waits again once the conversation is over)
    if (m_proc.state() != QProcess::NotRunning) {
        m_stopping = true;
        send("stop");
    }
    m_liveOn = true;
    // what was said lately, for her (the warm agent answers at once)
    toServe(QJsonObject{{QStringLiteral("context"), true}});
    if (!m_liveStart) {
        m_liveStart = new QTimer(this);
        m_liveStart->setSingleShot(true);
        m_liveStart->setInterval(20000);
        connect(m_liveStart, &QTimer::timeout, this, [this] {
            if (m_liveOn && m_state == QLatin1String("starting")) {
                m_error = tr("Frigg could not connect");
                emit textChanged();
                endLive();
            }
        });
    }
    m_liveStart->start();
    m_state = QStringLiteral("starting");
    emit stateChanged();
    emit liveChanged();
    emit activeChanged();
}

void Talk::endLive()
{
    if (!m_liveOn)
        return;
    m_liveOn = false;
    m_liveFirst.clear();
    if (m_liveStart)
        m_liveStart->stop();
    m_doing.clear();
    m_state = QStringLiteral("idle");
    emit stateChanged();
    emit textChanged();
    emit liveChanged();
    emit activeChanged();
    if (m_wake && m_proc.state() == QProcess::NotRunning)
        launch();
}

void Talk::liveState(const QString &state)
{
    if (!m_liveOn || state == m_state)
        return;
    if (state != QLatin1String("starting") && m_liveStart)
        m_liveStart->stop();
    if (state == QLatin1String("listening") && m_usingScreen) {
        m_usingScreen = false;
        emit textChanged();
    }
    m_state = state;
    emit stateChanged();
}

void Talk::liveHeard(const QString &text)
{
    if (m_liveOn && !text.trimmed().isEmpty())
        toServe(QJsonObject{{QStringLiteral("note"), QStringLiteral("user")}, {QStringLiteral("text"), text}});
    m_heard = text;
    m_said.clear();
    m_error.clear();
    emit textChanged();
}

void Talk::liveSaid(const QString &text)
{
    if (m_liveOn && !text.trimmed().isEmpty())
        toServe(QJsonObject{{QStringLiteral("note"), QStringLiteral("assistant")}, {QStringLiteral("text"), text}});
    m_said = text;
    emit textChanged();
}

void Talk::liveError(const QString &text)
{
    m_error = text;
    emit textChanged();
}

void Talk::liveEnded()
{
    endLive();
}

void Talk::liveFinished()
{
    endLive();
    emit finished();
}

// The token straight from ElevenLabs (the key from agent.env, the agent's id from
// `live setup`'s file): ~0.3 s, where `mobarchy-agent live token` took 2.5 (Python's start).
// Without them, the agent asks.
void Talk::fetchLiveToken()
{
    QString key;
    for (const QString &path : {QDir::homePath() + QStringLiteral("/.config/mobarchy/agent.env"),
                                QStringLiteral("/etc/mobarchy/agent.env")}) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly))
            continue;
        for (const QByteArray &raw : f.readAll().split('\n')) {
            const QByteArray line = raw.trimmed();
            if (line.startsWith("ELEVENLABS_API_KEY="))
                key = QString::fromUtf8(line.mid(19)).trimmed().remove(QLatin1Char('"')).remove(QLatin1Char('\''));
        }
        break;
    }
    QFile state(QDir::homePath() + QStringLiteral("/.config/mobarchy/frigg-elevenlabs.json"));
    const QString agent = state.open(QIODevice::ReadOnly)
        ? QJsonDocument::fromJson(state.readAll()).object().value(QStringLiteral("agent_id")).toString() : QString();
    if (key.isEmpty() || agent.isEmpty()) {
        auto *proc = new QProcess(this);
        connect(proc, &QProcess::finished, this, [this, proc] {
            proc->deleteLater();
            const QJsonObject o = QJsonDocument::fromJson(proc->readAllStandardOutput()).object();
            const QString token = o.value(QStringLiteral("token")).toString();
            emit liveToken(token, token.isEmpty() ? o.value(QStringLiteral("error")).toString(tr("No token")) : QString());
        });
        proc->start(Agent::program(), {QStringLiteral("live"), QStringLiteral("token"), QStringLiteral("--json")});
        return;
    }
    if (!m_net)
        m_net = new QNetworkAccessManager(this);
    QNetworkRequest req(QUrl(QStringLiteral("https://api.elevenlabs.io/v1/convai/conversation/token?agent_id=") + agent));
    req.setRawHeader("xi-api-key", key.toUtf8());
    req.setTransferTimeout(15000);
    QNetworkReply *reply = m_net->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        const QString token = QJsonDocument::fromJson(reply->readAll()).object().value(QStringLiteral("token")).toString();
        emit liveToken(token, token.isEmpty()
                                  ? tr("Frigg can't reach ElevenLabs: is there a network? (%1)").arg(reply->errorString())
                                  : QString());
    });
}

// The "phone" tool: to the warm agent (live serve), one JSON line; its events come back by id.
void Talk::askPhone(const QString &id, const QString &request)
{
    m_doing = tr("asking the phone");
    emit textChanged();
    toServe(QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("request"), request}});
}

void Talk::toServe(const QJsonObject &message)
{
    const QByteArray line = QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n';
    if (m_serve.state() == QProcess::NotRunning) {
        m_serveReady = false;
        m_servePending.clear();
        m_serve.start(Agent::program(), {QStringLiteral("live"), QStringLiteral("serve")});
    }
    if (m_serveReady)
        m_serve.write(line);
    else
        m_servePending += line;
}

void Talk::readServe()
{
    while (m_serve.canReadLine()) {
        const QJsonObject e = QJsonDocument::fromJson(m_serve.readLine().trimmed()).object();
        const QString kind = e.value(QStringLiteral("kind")).toString();
        const QString text = e.value(QStringLiteral("text")).toString();
        if (kind == QLatin1String("context")) {
            if (!text.isEmpty() && m_liveOn)
                emit liveContext(text);
        } else if (kind == QLatin1String("ready")) {
            m_serveReady = true;
            m_serveFailures = 0;
            m_serve.write(m_servePending);
            m_servePending.clear();
        } else if (kind == QLatin1String("tool") && m_liveOn) {
            m_doing = text;
            // (a tool that sees or drives the screen: the overlay out of the way, as with
            // her own engine, until the phone has answered)
            if (e.value(QStringLiteral("screen")).toBool())
                m_usingScreen = true;
            emit textChanged();
        } else if (kind == QLatin1String("answer")) {
            if (m_liveOn) {
                m_doing.clear();
                m_usingScreen = false;
                emit textChanged();
            }
            emit phoneAnswered(e.value(QStringLiteral("id")).toString(),
                               text.isEmpty() ? tr("The phone could not answer that.") : text);
        } else if (kind == QLatin1String("error")) {
            m_error = text;
            emit textChanged();
        }
    }
}

bool Talk::Say(const QString &text)
{
    if (!liveReady() || text.trimmed().isEmpty())
        return false;
    if (m_liveOn)
        endLive();
    m_liveFirst = text.trimmed();
    startLive();
    return m_liveOn;
}

void Talk::launch(bool enroll)
{
    QStringList args{QStringLiteral("talk")};
    if (enroll)
        args << QStringLiteral("--enroll");
    else if (m_wake)
        args << QStringLiteral("--wake");
    m_procWake = m_wake && !enroll;
    m_procEnroll = enroll;
    ++m_generation;
    m_proc.start(Agent::program(), args);
    emit enrollChanged();
}

void Talk::enroll()
{
    // (learning the voice is her own engine's: a live conversation ends first, or both talk)
    if (m_liveOn)
        endLive();
    m_heard.clear();
    m_said.clear();
    m_doing.clear();
    m_error.clear();
    m_enrollText.clear();
    m_enrollIndex = m_enrollCount = 0;
    emit textChanged();
    m_state = QStringLiteral("starting");
    emit stateChanged();
    if (active()) {
        // (the phrase's listener first stops: it would hear the sentences)
        m_enrollNext = true;
        send("stop");
        return;
    }
    launch(true);
}

void Talk::setWake(bool wake)
{
    if (wake == m_wake)
        return;
    m_wake = wake;
    m_failures = 0;
    emit wakeChanged();
    if (wake && !active())
        launch();
    else if (!wake && active() && !talking())
        send("stop");
    // (on, during a conversation without it: the next one waits for the phrase; off during
    // one: it ends with the conversation)
}

void Talk::stop()
{
    m_startNext = false;
    if (m_liveOn) {
        endLive();
        return;
    }
    if (!active())
        return;
    if (m_procWake) {
        send("sleep");
        return;
    }
    m_stopping = true;
    send("stop");
    // (it closes Claude Code and the audio, then exits; if not, end it: this one, not one
    // started since)
    const int generation = m_generation;
    QTimer::singleShot(5000, this, [this, generation] {
        if (active() && m_generation == generation)
            m_proc.kill();
    });
}

void Talk::pause()
{
    if (m_liveOn) {     // (to text: a live conversation ends; back to live starts another)
        endLive();
        return;
    }
    if (active() && talking())
        send("sleep");
}

void Talk::interrupt()
{
    if (m_liveOn) {
        emit liveInterrupt();
        return;
    }
    send("interrupt");
}

void Talk::send(const QByteArray &command)
{
    if (active())
        m_proc.write(command + '\n');
}

void Talk::readEvents()
{
    while (m_proc.canReadLine()) {
        const QJsonObject e = QJsonDocument::fromJson(m_proc.readLine().trimmed()).object();
        const QString kind = e.value(QStringLiteral("event")).toString();
        if (kind == QLatin1String("state")) {
            const QString state = e.value(QStringLiteral("state")).toString();
            // "Hei Frigg" heard, the phone unlocked: the conversation is the live agent's (the
            // phrase's listener stops, and waits again after it). What was said after the
            // phrase is not carried over: she listens anew.
            if (m_procWake && m_state == QLatin1String("waiting") && state != QLatin1String("waiting")
                && state != QLatin1String("idle") && !m_locked && liveReady()) {
                startLive();
                continue;
            }
            // (what Frigg was doing, a tool or a download, is done when its state moves on;
            // "starting" comes with a download)
            // (the answer is done: the overlay is back, to listen or to be closed)
            if (state == QLatin1String("listening") || state == QLatin1String("waiting")) {
                if (m_usingScreen) {
                    m_usingScreen = false;
                    emit textChanged();
                }
            }
            if (state != QLatin1String("starting") && !m_doing.isEmpty()) {
                m_doing.clear();
                emit textChanged();
            }
            if (state != m_state) {
                m_state = state;
                emit stateChanged();
            }
            // (the phrase was turned off during the conversation: it ends with it)
            if (state == QLatin1String("waiting") && m_procWake && !m_wake)
                send("stop");
            continue;
        }
        if (kind == QLatin1String("enroll")) {
            m_enrollText = e.value(QStringLiteral("text")).toString();
            m_enrollIndex = e.value(QStringLiteral("index")).toInt();
            m_enrollCount = e.value(QStringLiteral("count")).toInt();
            emit enrollChanged();
            continue;
        }
        if (kind == QLatin1String("enrolled")) {
            m_enrollText.clear();
            emit enrollChanged();
            continue;
        }
        if (kind == QLatin1String("heard")) {
            m_heard = e.value(QStringLiteral("text")).toString();
            m_guest = e.value(QStringLiteral("voice")).toString() == QLatin1String("guest");
            m_usingScreen = false;
            m_said.clear();
            m_error.clear();
        } else if (kind == QLatin1String("said")) {
            m_said = m_said.isEmpty() ? e.value(QStringLiteral("text")).toString()
                                      : m_said + QLatin1Char(' ') + e.value(QStringLiteral("text")).toString();
        } else if (kind == QLatin1String("tool")) {
            m_doing = e.value(QStringLiteral("text")).toString();
            if (e.value(QStringLiteral("screen")).toBool())
                m_usingScreen = true;
        } else if (kind == QLatin1String("error")) {
            m_error = e.value(QStringLiteral("text")).toString();
        } else {
            continue;
        }
        emit textChanged();
    }
}
