#include "keyringprompter.h"

#include "secretexchange.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QLoggingCategory>

#include <openssl/crypto.h>

Q_LOGGING_CATEGORY(lcPrompter, "mobarchy.keyring", QtInfoMsg)

namespace {
const auto ServiceName = QStringLiteral("org.gnome.keyring.SystemPrompter");
const auto PrompterPath = QStringLiteral("/org/gnome/keyring/Prompter");
const auto CallbackInterface = QStringLiteral("org.gnome.keyring.internal.Prompter.Callback");
}

KeyringPrompter::KeyringPrompter(QObject *parent)
    : QObject(parent)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    m_watcher.setConnection(bus);
    m_watcher.setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
    connect(&m_watcher, &QDBusServiceWatcher::serviceUnregistered, this, &KeyringPrompter::dropService);
    if (!bus.registerObject(PrompterPath, this, QDBusConnection::ExportScriptableSlots))
        qCWarning(lcPrompter) << "cannot offer" << PrompterPath;
    // (queued: a gcr-prompter that got there first goes when it is idle, and the name is ours)
    bus.interface()->registerService(ServiceName, QDBusConnectionInterface::QueueService,
                                     QDBusConnectionInterface::DontAllowReplacement);
}

KeyringPrompter::~KeyringPrompter() = default;

void KeyringPrompter::setHeld(bool held)
{
    if (held == m_held)
        return;
    m_held = held;
    emit changed();
    if (!held && m_showing && !m_confirming)
        checkStillLocked();
}

// The phone unlocked while a prompt waited: unlocking it unlocks the keyring too (the PIN,
// pam_gnome_keyring), and the question is out of date.
void KeyringPrompter::checkStillLocked()
{
    QDBusMessage m = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.secrets"), QStringLiteral("/org/freedesktop/secrets/aliases/default"),
        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    m << QStringLiteral("org.freedesktop.Secret.Collection") << QStringLiteral("Locked");
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        const QDBusPendingReply<QDBusVariant> r = *w;
        if (!r.isError() && !r.value().variant().toBool() && m_showing && !m_confirming) {
            qCInfo(lcPrompter) << "the keyring is unlocked: the prompt is dropped";
            cancel();
        }
        w->deleteLater();
    });
}

void KeyringPrompter::BeginPrompting(const QDBusObjectPath &callback)
{
    const Client client{message().service(), callback.path()};
    if (m_waiting.contains(client) || (m_hasCurrent && m_current == client)) {
        sendErrorReply(QDBusError::Failed, QStringLiteral("Already begun prompting for this prompt callback"));
        return;
    }
    m_watcher.addWatchedService(client.service);
    m_waiting << client;
    // (after this call's reply: the callback is called from the event loop)
    QMetaObject::invokeMethod(this, &KeyringPrompter::next, Qt::QueuedConnection);
}

void KeyringPrompter::next()
{
    if (m_hasCurrent || m_waiting.isEmpty())
        return;
    m_current = m_waiting.takeFirst();
    m_hasCurrent = true;
    m_exchange = std::make_unique<SecretExchange>();
    m_properties.clear();
    ready(QString(), m_exchange->begin());
}

void KeyringPrompter::ready(const QString &reply, const QString &exchange)
{
    QDBusMessage m = QDBusMessage::createMethodCall(m_current.service, m_current.path, CallbackInterface,
                                                    QStringLiteral("PromptReady"));
    m.setAutoStartService(false);
    m << reply << QVariant::fromValue(QVariantMap()) << exchange;
    const Client client = m_current;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, client](QDBusPendingCallWatcher *w) {
        if (w->isError() && m_hasCurrent && m_current == client) {
            qCWarning(lcPrompter) << "the prompt's client didn't answer:" << w->error().message();
            finish(client, false);
        }
        w->deleteLater();
    });
}

bool KeyringPrompter::isCurrent(const QDBusObjectPath &callback)
{
    return m_hasCurrent && m_current == Client{message().service(), callback.path()};
}

void KeyringPrompter::PerformPrompt(const QDBusObjectPath &callback, const QString &type,
                                    const QVariantMap &properties, const QString &exchange)
{
    if (!isCurrent(callback)) {
        sendErrorReply(QDBusError::Failed, QStringLiteral("Not begun prompting for this prompt callback"));
        return;
    }
    if (m_showing) {
        sendErrorReply(QDBusError::Failed, QStringLiteral("Already performing a prompt for this prompt callback"));
        return;
    }
    if (type != u"password" && type != u"confirm") {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Invalid type argument"));
        return;
    }
    if (!m_exchange->receive(exchange)) {
        sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Invalid secret exchange received"));
        return;
    }
    for (auto it = properties.cbegin(); it != properties.cend(); ++it)
        m_properties.insert(it.key(), it.value());
    m_confirming = type == u"confirm";
    m_showing = true;
    emit changed();
    if (!warning().isEmpty())
        emit failed();
    if (!m_held && !m_confirming)
        checkStillLocked();
}

void KeyringPrompter::answer(const QString &password)
{
    if (!m_showing || m_confirming)
        return;
    QByteArray secret = password.toUtf8();
    const QString exchange = m_exchange->send(secret);
    OPENSSL_cleanse(secret.data(), size_t(secret.size()));
    m_showing = false;
    emit changed();
    ready(exchange.isEmpty() ? QStringLiteral("no") : QStringLiteral("yes"),
          exchange.isEmpty() ? m_exchange->begin() : exchange);
}

void KeyringPrompter::confirm()
{
    if (!m_showing || !m_confirming)
        return;
    m_showing = false;
    emit changed();
    ready(QStringLiteral("yes"), m_exchange->begin());
}

void KeyringPrompter::cancel()
{
    if (!m_showing)
        return;
    m_showing = false;
    emit changed();
    ready(QStringLiteral("no"), m_exchange->begin());
}

void KeyringPrompter::StopPrompting(const QDBusObjectPath &callback)
{
    const Client client{message().service(), callback.path()};
    if (m_waiting.removeOne(client) || (m_hasCurrent && m_current == client))
        finish(client, true);
}

void KeyringPrompter::finish(const Client &client, bool tellIt)
{
    if (m_hasCurrent && m_current == client) {
        m_hasCurrent = false;
        m_current = {};
        m_exchange.reset();
        m_properties.clear();
        m_showing = false;
        emit changed();
    }
    if (tellIt) {
        QDBusMessage m = QDBusMessage::createMethodCall(client.service, client.path, CallbackInterface,
                                                        QStringLiteral("PromptDone"));
        m.setAutoStartService(false);
        QDBusConnection::sessionBus().asyncCall(m);
    }
    QMetaObject::invokeMethod(this, &KeyringPrompter::next, Qt::QueuedConnection);
}

void KeyringPrompter::dropService(const QString &service)
{
    m_watcher.removeWatchedService(service);
    m_waiting.removeIf([&](const Client &c) { return c.service == service; });
    if (m_hasCurrent && m_current.service == service)
        finish(m_current, false);
}
