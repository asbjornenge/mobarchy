// Frigg, a live voice conversation with the agent (ADR 0026): `mobarchy-agent talk`, its
// JSON events (state, heard, said, tool, error) and its commands (stop, interrupt, sleep,
// wake). With `wake` on, it runs between conversations too, waiting for "Hei Frigg".
//
// Live (2026-12-01): with an ElevenLabs agent set up (`mobarchy-agent live setup`), a
// conversation started from the screen is that agent's instead, run in Qt WebEngine by
// FriggLive.qml (ElevenLabs' client, Chromium's echo canceller). This object stays what the
// screen shows: the page tells it (liveState, liveHeard, liveSaid, liveError, liveEnded), and
// asks the phone's agent through it (askPhone; phoneAnswered).
#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QProcess>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

class Talk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    // A conversation is on.
    Q_PROPERTY(bool active READ active NOTIFY activeChanged)
    // "listening" | "thinking" | "speaking" | "idle" (and "starting" before the first);
    // "waiting" for the wake phrase
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    // A conversation is on (not just waiting for the phrase).
    Q_PROPERTY(bool talking READ talking NOTIFY stateChanged)
    // Wait for "Hei Frigg" (the microphone stays on).
    Q_PROPERTY(bool wake READ wake WRITE setWake NOTIFY wakeChanged)
    // What the owner said last, and what Frigg has said of its answer so far.
    Q_PROPERTY(QString heard READ heard NOTIFY textChanged)
    Q_PROPERTY(QString said READ said NOTIFY textChanged)
    // Frigg uses the screen in this answer (a screenshot, a tap): the overlay keeps out of
    // the way until she has answered.
    Q_PROPERTY(bool usingScreen READ usingScreen NOTIFY textChanged)
    // On a locked phone: what was heard wasn't the owner's voice (Voice Match)
    Q_PROPERTY(bool guest READ guest NOTIFY textChanged)
    // What Frigg is doing (a tool), and what went wrong last.
    Q_PROPERTY(QString doing READ doing NOTIFY textChanged)
    Q_PROPERTY(QString error READ error NOTIFY textChanged)
    // Learning the owner's voice (Voice Match): the sentence to read, which of how many.
    Q_PROPERTY(bool enrolling READ enrolling NOTIFY enrollChanged)
    Q_PROPERTY(QString enrollText READ enrollText NOTIFY enrollChanged)
    Q_PROPERTY(int enrollIndex READ enrollIndex NOTIFY enrollChanged)
    Q_PROPERTY(int enrollCount READ enrollCount NOTIFY enrollChanged)
    // An ElevenLabs agent is set up; a live conversation is on (FriggLive runs it).
    Q_PROPERTY(bool liveReady READ liveReady NOTIFY liveChanged)
    Q_PROPERTY(bool liveOn READ liveOn NOTIFY liveChanged)
    // What a live conversation opens with (a reminder's answer, Say): the page tells the
    // agent to say it first.
    Q_PROPERTY(QString liveFirstMessage READ liveFirstMessage NOTIFY liveChanged)
    // The phone is locked: "Hei Frigg" stays with her own engine there (Voice Match decides
    // what a voice may do; the live agent's phone tool reaches everything).
    Q_PROPERTY(bool locked MEMBER m_locked NOTIFY liveChanged)
    // the sound in the room from a Bluetooth device (a car, a speaker: not headphones): the
    // microphone hears her there and the browser's echo cancelling does not take it away, so
    // the live page mutes it while she speaks (she is stopped with a tap then)
    Q_PROPERTY(bool roomSpeaker MEMBER m_roomSpeaker NOTIFY liveChanged)
    // the assistant's name (ADR 0060: the owner's; in what she says here), and whether the
    // owner chose her live voice (ElevenLabs): live only then, and only when set up
    Q_PROPERTY(QString assistantName READ assistantName WRITE setAssistantName NOTIFY liveChanged)
    // (its language: "auto" or a code; a change, as a new name, sets the live agent up anew)
    Q_PROPERTY(QString assistantLanguage READ assistantLanguage WRITE setAssistantLanguage NOTIFY liveChanged)
    Q_PROPERTY(bool liveVoice MEMBER m_liveVoice NOTIFY liveChanged)
    Q_PROPERTY(bool liveSetUp READ liveSetUp CONSTANT)

public:
    explicit Talk(QObject *parent = nullptr);
    ~Talk() override;

    bool active() const { return m_proc.state() != QProcess::NotRunning || m_liveOn; }
    bool talking() const
    {
        return active() && m_state != QLatin1String("waiting") && m_state != QLatin1String("idle");
    }
    bool wake() const { return m_wake; }
    void setWake(bool wake);
    QString state() const { return m_state; }
    QString heard() const { return m_heard; }
    QString said() const { return m_said; }
    bool guest() const { return m_guest; }
    bool usingScreen() const { return m_usingScreen; }
    QString doing() const { return m_doing; }
    QString error() const { return m_error; }
    bool enrolling() const { return m_procEnroll && active(); }
    QString enrollText() const { return m_enrollText; }
    int enrollIndex() const { return m_enrollIndex; }
    int enrollCount() const { return m_enrollCount; }
    bool liveReady() const;
    bool liveSetUp() const;
    QString assistantName() const { return m_name; }
    void setAssistantName(const QString &name);
    QString assistantLanguage() const { return m_language; }
    void setAssistantLanguage(const QString &language);
    bool liveOn() const { return m_liveOn; }
    QString liveFirstMessage() const { return m_liveFirst; }
    bool locked() const { return m_locked; }

    // start a conversation
    Q_INVOKABLE void start();
    // start one live, if an agent is set up (else as start())
    Q_INVOKABLE void startLive();
    // the owner started a new conversation: a live one ends, and the next starts with nothing
    // of what was said before
    Q_INVOKABLE void newConversation();
    // (ADR 0060) a wake phrase for this name can be listened for: its model is there
    // (hei_<name>.onnx, as mobarchy_agent.assistant names it)
    Q_INVOKABLE bool wakeAvailable(const QString &name) const;
    // (D-Bus, org.mobarchy.Frigg Say: a reminder's answer, ADR 0026) Frigg wakes and says it,
    // and the conversation goes on; false if she can't (no live agent, a call)
    Q_SCRIPTABLE Q_INVOKABLE bool Say(const QString &text);
    // (D-Bus, org.mobarchy.Frigg SetAssistant, ADR 0060: the agent's tool) the assistant's
    // name, voice ("phone" | "elevenlabs") and language ("auto" or a code); "" leaves one as it is
    Q_SCRIPTABLE Q_INVOKABLE void SetAssistant(const QString &name, const QString &voice, const QString &language);
    // From the live page: what it is at, what was heard and said, and that it ended.
    Q_INVOKABLE void liveState(const QString &state);
    Q_INVOKABLE void liveHeard(const QString &text);
    Q_INVOKABLE void liveSaid(const QString &text);
    Q_INVOKABLE void liveError(const QString &text);
    Q_INVOKABLE void liveEnded();
    // the agent ended it ("thanks, that's all", or two quiet minutes): the screen closes too
    Q_INVOKABLE void liveFinished();
    // A conversation's token, for the page (the key stays with the agent): liveToken comes.
    Q_INVOKABLE void fetchLiveToken();
    // The agent's "phone" tool: the request to the phone's agent (the chat's conversation);
    // phoneAnswered(id, answer) comes.
    Q_INVOKABLE void askPhone(const QString &id, const QString &request);
    // end it (with the wake phrase on, wait for it again)
    Q_INVOKABLE void stop();
    // Stop listening and speaking but keep the conversation (the process, Claude's session):
    // start() goes on at once. (Frigg in text.)
    Q_INVOKABLE void pause();
    // learn the owner's voice: Frigg asks for a few sentences
    Q_INVOKABLE void enroll();
    // stop speaking, listen
    Q_INVOKABLE void interrupt();

signals:
    void activeChanged();
    void wakeChanged();
    void enrollChanged();
    void stateChanged();
    void textChanged();
    void liveChanged();
    void finished();
    void liveToken(const QString &token, const QString &error);
    void phoneAnswered(const QString &id, const QString &answer);
    // what was said lately, for the live agent (its conversations start blank): the page gives
    // it to her as context
    void liveContext(const QString &text);
    // a tap on her while she speaks live: the page opens the microphone for the owner
    void liveInterrupt();
    // SetAssistant's: the shell's settings take it (Assistant)
    void assistantAsked(const QString &name, const QString &voice, const QString &language);

private:
    void readEvents();
    void send(const QByteArray &command);
    void launch(bool enroll = false);

    QProcess m_proc;
    QString m_state = QStringLiteral("idle");
    QString m_heard, m_said, m_doing, m_error;
    bool m_guest = false;
    bool m_usingScreen = false;
    bool m_wake = false;
    bool m_procWake = false;    // the running process waits for the phrase
    bool m_procEnroll = false;  // it learns the owner's voice
    bool m_enrollNext = false;  // enroll() waits for the running process to end
    bool m_stopping = false;    // told to stop (and killed if it doesn't): its end is no error
    bool m_startNext = false;   // start() while it was stopping: again once it has ended
    int m_generation = 0;       // each process started: a kill meant for one spares the next
    QString m_enrollText;
    int m_enrollIndex = 0, m_enrollCount = 0;
    int m_failures = 0;     // quick exits in a row, waiting for the phrase
    bool m_liveOn = false;
    bool m_locked = false;
    bool m_roomSpeaker = false;
    bool m_liveVoice = false;
    bool m_freshConversation = false;
    QString m_name = QStringLiteral("Frigg");
    QString m_language = QStringLiteral("auto");
    QTimer *m_resetup = nullptr;
    QElapsedTimer m_born;
    void liveSetupAgain();
    QString m_liveFirst;
    // The phone's agent, kept warm for the live conversation (`mobarchy-agent live serve`):
    // the "phone" tool's requests go to it.
    QProcess m_serve;
    QByteArray m_servePending;      // requests written before it is ready
    bool m_serveReady = false;
    int m_serveFailures = 0;
    QNetworkAccessManager *m_net = nullptr;
    void readServe();
    void toServe(const QJsonObject &message);
    QTimer *m_liveStart = nullptr;   // a live start that never got going ends, said so
    void endLive(bool byOwner = false);
};
