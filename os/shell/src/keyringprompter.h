// The keyring's prompts (ADR 0047): gnome-keyring-daemon, and anything else using GCR, asks
// org.gnome.keyring.SystemPrompter to ask the owner. The shell answers on that name, so the
// question is the shell's sheet (KeyringSheet.qml) and not GNOME's dialog; gcr-prompter is
// D-Bus activated only when no one has the name (no shell).
//
// The protocol, as gcr-system-prompter.c: a client calls BeginPrompting with the path of its
// callback; when its turn comes the prompter calls PromptReady there with its public key. The
// client's PerformPrompt shows a prompt ("password" or "confirm"), answered by PromptReady
// ("yes" or "no", the secret encrypted: SecretExchange). StopPrompting ends it (PromptDone).
#pragma once

#include <QDBusContext>
#include <QDBusObjectPath>
#include <QDBusServiceWatcher>
#include <QList>
#include <QObject>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <memory>

class SecretExchange;

class KeyringPrompter : public QObject, protected QDBusContext
{
    Q_OBJECT
    QML_ELEMENT
    Q_CLASSINFO("D-Bus Interface", "org.gnome.keyring.internal.Prompter")
    // A prompt is waiting for the owner (the sheet is up when the phone isn't locked).
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(bool confirming READ confirming NOTIFY changed)      // yes or no, not a password
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(QString message READ promptMessage NOTIFY changed)
    Q_PROPERTY(QString description READ description NOTIFY changed)
    Q_PROPERTY(QString warning READ warning NOTIFY changed)         // a wrong one, last time
    Q_PROPERTY(QString continueLabel READ continueLabel NOTIFY changed)
    Q_PROPERTY(QString cancelLabel READ cancelLabel NOTIFY changed)
    // The shell says so while the phone is locked: the prompt waits.
    Q_PROPERTY(bool held READ held WRITE setHeld NOTIFY changed)

public:
    explicit KeyringPrompter(QObject *parent = nullptr);
    ~KeyringPrompter() override;

    bool active() const { return m_showing; }
    bool confirming() const { return m_confirming; }
    QString title() const { return text("title"); }
    QString promptMessage() const { return text("message"); }
    QString description() const { return text("description"); }
    QString warning() const { return text("warning"); }
    QString continueLabel() const { return text("continue-label"); }
    QString cancelLabel() const { return text("cancel-label"); }
    bool held() const { return m_held; }
    void setHeld(bool held);

    Q_INVOKABLE void answer(const QString &password);
    Q_INVOKABLE void confirm();
    Q_INVOKABLE void cancel();

public slots:
    Q_SCRIPTABLE void BeginPrompting(const QDBusObjectPath &callback);
    Q_SCRIPTABLE void PerformPrompt(const QDBusObjectPath &callback, const QString &type,
                                    const QVariantMap &properties, const QString &exchange);
    Q_SCRIPTABLE void StopPrompting(const QDBusObjectPath &callback);

signals:
    void changed();
    void failed();      // the last password was wrong (the pad shakes)

private:
    struct Client {
        QString service;
        QString path;
        bool operator==(const Client &) const = default;
    };
    QString text(const char *name) const { return m_properties.value(QLatin1String(name)).toString(); }
    bool isCurrent(const QDBusObjectPath &callback);
    void next();
    void ready(const QString &reply, const QString &exchange);
    void finish(const Client &client, bool tellIt);
    void dropService(const QString &service);
    void checkStillLocked();

    QDBusServiceWatcher m_watcher;
    QList<Client> m_waiting;
    Client m_current;
    bool m_hasCurrent = false;
    std::unique_ptr<SecretExchange> m_exchange;
    QVariantMap m_properties;
    bool m_showing = false;
    bool m_confirming = false;
    bool m_held = false;
};
