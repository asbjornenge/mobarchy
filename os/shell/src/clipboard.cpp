#include "clipboard.h"

#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QSaveFile>
#include <QStandardPaths>
#include <QtGui/qguiapplication_platform.h>

#include <fcntl.h>
#include <memory>
#include <thread>
#include <unistd.h>
#include <wayland-client.h>

namespace {
// The text types, in order of preference.
const QStringList TextTypes = {QStringLiteral("text/plain;charset=utf-8"), QStringLiteral("UTF8_STRING"),
                               QStringLiteral("text/plain"), QStringLiteral("TEXT"), QStringLiteral("STRING")};
// Password managers mark secrets with this (KDE's convention, also used by KeePassXC).
const QString SecretHint = QStringLiteral("x-kde-passwordManagerHint");
// A copy this process put there carries this, so it doesn't read back what it just set:
// this process's, by its number. The shell's apps (Messages, Phone...) are processes of
// their own with the same program: a mark they all shared had the shell that keeps the
// copies take a message copied in Messages for its own and leave it with Messages, which
// was frozen out of sight a moment later: nothing to paste (2026-11-13).
const QString OwnPrefix = QStringLiteral("application/x-mobarchy-shell");
const QString OwnType = OwnPrefix + QStringLiteral("-%1").arg(QCoreApplication::applicationPid());

wl_display *display()
{
    auto *app = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    return app ? app->display() : nullptr;
}
} // namespace

// --- device and source ---------------------------------------------------------------------

ClipboardDevice::~ClipboardDevice()
{
    qDeleteAll(m_offers);
    destroy();
}

void ClipboardDevice::zwlr_data_control_device_v1_data_offer(struct ::zwlr_data_control_offer_v1 *id)
{
    m_offers.insert(id, new ClipboardOffer(id));
}

void ClipboardDevice::zwlr_data_control_device_v1_selection(struct ::zwlr_data_control_offer_v1 *id)
{
    ClipboardOffer *offer = m_offers.take(id);
    // offers that were announced but not selected are stale now
    qDeleteAll(m_offers);
    m_offers.clear();
    m_clipboard->onSelection(offer);
}

void ClipboardDevice::zwlr_data_control_device_v1_primary_selection(struct ::zwlr_data_control_offer_v1 *id)
{
    // what is selected (marked) in an app: the shell offers to copy it
    m_clipboard->onPrimarySelection(m_offers.take(id));
}

void ClipboardDevice::zwlr_data_control_device_v1_finished()
{
    qWarning() << "clipboard: data control device finished";
}

// --- what the shell offers, handed out beside the shell's own work ---------------------------
//
// The shell is asked for what it holds as any app is: an event, "send this type down this
// pipe". Qt, in the shell, reads the clipboard whenever a window of the shell's gets the
// keyboard (its text fields ask whether there is text to paste), and that read waits, with
// everything else in the shell, until the text comes or a second has gone. Asked of the
// shell itself, the answer was an event waiting behind that read: two seconds (two text
// types tried) in which the shell drew nothing, at every return to home with something
// copied (2026-11-11). So the offer is not the main thread's: it has an event queue of its
// own, and a thread that does nothing but answer it.
namespace {
struct Offered {
    QHash<QString, QByteArray> data;
};

wl_event_queue *g_offerQueue = nullptr;

void offerSend(void *data, zwlr_data_control_source_v1 *, const char *mime, int32_t fd)
{
    // (a picture is megabytes, and the app pasting reads at its own pace: written by a
    // thread of its own, the next question not kept waiting. QByteArray shares its data.)
    std::thread([bytes = static_cast<Offered *>(data)->data.value(QString::fromUtf8(mime)), fd] {
        const char *p = bytes.constData();
        qsizetype left = bytes.size();
        while (left > 0) {
            const ssize_t n = ::write(fd, p, size_t(left));
            if (n < 0 && errno == EINTR)
                continue;
            if (n <= 0)
                break;
            p += n;
            left -= n;
        }
        ::close(fd);
    }).detach();
}

// (another copy took its place: let go of here, on the thread that answers for it)
void offerCancelled(void *data, zwlr_data_control_source_v1 *source)
{
    zwlr_data_control_source_v1_destroy(source);
    delete static_cast<Offered *>(data);
}

const zwlr_data_control_source_v1_listener OfferListener = {offerSend, offerCancelled};

// The queue and its thread, made at the first offer; they live as long as the shell.
wl_event_queue *offerQueue()
{
    if (g_offerQueue)
        return g_offerQueue;
    wl_display *dpy = display();
    if (!dpy)
        return nullptr;
    g_offerQueue = wl_display_create_queue(dpy);
    std::thread([dpy, queue = g_offerQueue] {
        while (wl_display_dispatch_queue(dpy, queue) != -1) {}
    }).detach();
    return g_offerQueue;
}
} // namespace

// --- Clipboard -----------------------------------------------------------------------------

Clipboard::Clipboard(QObject *parent)
    : QObject(parent)
    , m_manager(new DataControlManager)
{
    m_manager->setParent(this);
    m_forget.setSingleShot(true);
    m_forget.setInterval(SecretSeconds * 1000);
    connect(&m_forget, &QTimer::timeout, this, &Clipboard::forget);
    connect(m_manager, &DataControlManager::activeChanged, this, &Clipboard::setup);
    m_manager->bind();
}

Clipboard::~Clipboard()
{
    delete m_device;
}

void Clipboard::setup()
{
    auto *app = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    if (m_device || !m_manager->isActive() || !app || !app->seat())
        return;
    m_device = new ClipboardDevice(m_manager->get_data_device(app->seat()), this);
    emit supportedChanged();
}

namespace {
// What the shell keeps, kept through a restart of the shell too: in the session's runtime
// directory (memory, the owner's alone, gone with the session).
QString keptPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/mobarchy/clipboard");
}
} // namespace

void Clipboard::onSelection(ClipboardOffer *offer)
{
    ++m_generation;
    // The first word of the clipboard after a start: nothing there, and the shell had a
    // copy when it stopped (its own restart emptied the clipboard): that copy again.
    const bool atStart = !m_selectionSeen;
    m_selectionSeen = true;
    if (m_keeper && atStart && !offer) {
        QFile kept(keptPath());
        if (kept.open(QIODevice::ReadOnly)) {
            QHash<QString, QByteArray> data;
            QDataStream in(&kept);
            in >> data;
            if (in.status() == QDataStream::Ok && !data.isEmpty()) {
                for (const QString &t : TextTypes) {
                    if (const QByteArray text = data.value(t); !text.isEmpty() && text.size() <= MaxBytes) {
                        received(QString::fromUtf8(text), true);
                        break;
                    }
                }
                own(data);
                return;
            }
        }
    }
    // (a secret is not kept through a restart: what was kept before it is not what is copied)
    if (m_keeper && offer && offer->mimeTypes.contains(SecretHint))
        QFile::remove(keptPath());
    // (another's copy now: the secret the shell held is not the clipboard any more)
    if (!offer || !offer->mimeTypes.contains(OwnType))
        m_holdsSecret = false;
    // (emptied: a password manager clearing what it put there, or its owner gone)
    if (!offer)
        forget();
    // An app's copy is taken over, to be there when its app isn't. Not the shell's own. A
    // secret too (a password manager's, marked so): held in memory alone, marked as it was,
    // and taken away again after SecretSeconds. Left with its password manager, the
    // clipboard was only as quick as that app: Qt in the shell reads the clipboard at every
    // focus of a window of the shell's, and with a password copied in an app that did not
    // answer, the shell stood two seconds at each (2026-11-12: twenty times in three minutes).
    // (asked of the offer before the text's reading, below, lets go of it)
    if (m_keeper && offer && !offer->mimeTypes.contains(OwnType))
        takeOver(offer);
    read(offer, m_reading, [this](const QString &text, bool keep) { received(text, keep); });
}

namespace {
// What one take-over has read so far.
struct Taking {
    QHash<QString, QByteArray> data;
    qsizetype bytes = 0;
    int pending = 0;
    bool done = false;
};

// (X11's bookkeeping, offered by XWayland's apps: not content)
bool isContent(const QString &type)
{
    static const QStringList NotContent = {QStringLiteral("TARGETS"), QStringLiteral("MULTIPLE"),
                                           QStringLiteral("TIMESTAMP"), QStringLiteral("SAVE_TARGETS")};
    // (nor another Mobarchy process's mark on its copy)
    return !type.isEmpty() && !NotContent.contains(type) && !type.startsWith(OwnPrefix);
}
} // namespace

void Clipboard::takeOver(ClipboardOffer *offer)
{
    QStringList types;
    for (const QString &t : std::as_const(offer->mimeTypes))
        if (isContent(t) && !types.contains(t) && types.size() < KeepTypes)
            types << t;
    auto taking = std::make_shared<Taking>();
    const int generation = m_generation;
    const bool secret = offer->mimeTypes.contains(SecretHint);
    const auto finish = [this, taking, generation, secret] {
        if (taking->done)
            return;
        taking->done = true;
        // (another copy since, or more than is kept: left with its app)
        if (generation != m_generation || taking->data.isEmpty() || taking->bytes > KeepBytes)
            return;
        // (its text, known from here: the shell's own offer that follows ends the reading of
        // the app's)
        for (const QString &t : TextTypes) {
            if (const QByteArray text = taking->data.value(t); !text.isEmpty() && text.size() <= MaxBytes) {
                received(QString::fromUtf8(text), !secret);
                break;
            }
        }
        if (secret)     // (marked as it was, whatever the mark's content was read as)
            taking->data.insert(SecretHint, QByteArrayLiteral("secret"));
        own(taking->data);
    };
    for (const QString &type : std::as_const(types)) {
        int fds[2];
        if (pipe2(fds, O_CLOEXEC | O_NONBLOCK) != 0)
            continue;
        offer->receive(type, fds[1]);
        ::close(fds[1]);
        taking->pending++;
        auto *notifier = new QSocketNotifier(fds[0], QSocketNotifier::Read, this);
        auto buffer = std::make_shared<QByteArray>();
        connect(notifier, &QSocketNotifier::activated, this, [notifier, buffer, taking, type, finish](QSocketDescriptor fd) {
            char chunk[65536];
            for (;;) {
                const ssize_t n = ::read(int(fd), chunk, sizeof chunk);
                if (n > 0) {
                    taking->bytes += n;
                    if (taking->bytes <= KeepBytes)
                        buffer->append(chunk, n);
                    continue;
                }
                if (n < 0 && (errno == EAGAIN || errno == EINTR))
                    return;     // more to come
                break;          // the end (or an error)
            }
            notifier->setEnabled(false);
            ::close(int(fd));
            notifier->deleteLater();
            if (!taking->done && !buffer->isEmpty())
                taking->data.insert(type, *buffer);
            if (--taking->pending == 0)
                finish();
        });
        // (an app that doesn't hand a type over: the rest is taken without it)
        QTimer::singleShot(KeepWaitMs, notifier, [notifier, taking, finish] {
            if (!notifier->isEnabled())
                return;
            notifier->setEnabled(false);
            ::close(int(notifier->socket()));
            notifier->deleteLater();
            if (--taking->pending == 0)
                finish();
        });
    }
    wl_display_flush(display());
    if (taking->pending == 0)
        finish();
}

void Clipboard::own(const QHash<QString, QByteArray> &data)
{
    if (!m_device)
        return;
    wl_event_queue *queue = offerQueue();
    if (!queue)
        return;
    // The source is made through a copy of the manager that belongs to the offers' queue:
    // its events are that thread's from the start. (The one before is let go of when the
    // compositor says this one took its place.)
    auto *manager = static_cast<zwlr_data_control_manager_v1 *>(wl_proxy_create_wrapper(m_manager->object()));
    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(manager), queue);
    zwlr_data_control_source_v1 *source = zwlr_data_control_manager_v1_create_data_source(manager);
    wl_proxy_wrapper_destroy(manager);
    zwlr_data_control_source_v1_add_listener(source, &OfferListener, new Offered{data});
    for (auto it = data.begin(); it != data.end(); ++it)
        zwlr_data_control_source_v1_offer(source, it.key().toUtf8().constData());
    zwlr_data_control_source_v1_offer(source, OwnType.toUtf8().constData());
    m_device->set_selection(source);
    wl_display_flush(display());
    m_holdsSecret = data.contains(SecretHint);
    if (m_holdsSecret)
        m_forget.start();
    if (m_keeper && !m_holdsSecret) {
        QDir().mkpath(QFileInfo(keptPath()).path());
        QSaveFile kept(keptPath());
        if (kept.open(QIODevice::WriteOnly)) {
            kept.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
            QDataStream out(&kept);
            out << data;
            kept.commit();
        }
    }
}

void Clipboard::forget()
{
    m_forget.stop();
    // (a secret the shell holds for its password manager: off the clipboard, as that app
    // would have taken it)
    if (m_holdsSecret && m_device) {
        m_holdsSecret = false;
        ++m_generation;
        m_device->set_selection(nullptr);
        wl_display_flush(display());
    }
    if (m_text.isEmpty() && !m_secret)
        return;
    m_text.clear();
    m_secret = false;
    emit changed();
}

void Clipboard::onPrimarySelection(ClipboardOffer *offer)
{
    // The selection there was when the shell started is old news (none there is told too,
    // as no offer: what comes after that is new). The same text selected again is a new
    // selection: said again.
    const bool atStart = !m_primarySeen;
    m_primarySeen = true;
    if (!offer && !m_selected.isEmpty()) {      // (nothing selected any more)
        m_selected.clear();
        emit selectedChanged();
    }
    read(offer, m_readingPrimary, [this, atStart](const QString &text, bool keep) {
        if (!keep)      // a secret is not offered for copying
            return;
        m_selected = text;
        if (!atStart)
            emit selectedChanged();
    });
}

void Clipboard::read(ClipboardOffer *offer, QPointer<QSocketNotifier> &reading,
                     std::function<void(const QString &, bool)> done)
{
    if (reading) {      // a read still running is for an older selection
        if (reading->isEnabled())
            ::close(int(reading->socket()));
        delete reading;
    }
    if (!offer)         // cleared (its owner went away)
        return;
    QString type;
    if (!offer->mimeTypes.contains(OwnType)) {
        for (const QString &t : TextTypes) {
            if (offer->mimeTypes.contains(t)) {
                type = t;
                break;
            }
        }
    }
    const bool keep = !offer->mimeTypes.contains(SecretHint);
    int fds[2];
    if (type.isEmpty() || pipe2(fds, O_CLOEXEC | O_NONBLOCK) != 0) {   // ours, or not text
        delete offer;
        return;
    }
    offer->receive(type, fds[1]);
    ::close(fds[1]);
    wl_display_flush(display());
    delete offer;

    auto *notifier = new QSocketNotifier(fds[0], QSocketNotifier::Read, this);
    reading = notifier;
    auto buffer = std::make_shared<QByteArray>();
    connect(notifier, &QSocketNotifier::activated, this, [notifier, buffer, keep, done](QSocketDescriptor fd) {
        char chunk[16384];
        for (;;) {
            const ssize_t n = ::read(int(fd), chunk, sizeof chunk);
            if (n > 0) {
                if (buffer->size() + n > MaxBytes) {   // too big for a text clipboard
                    buffer->clear();
                    break;
                }
                buffer->append(chunk, n);
                continue;
            }
            if (n < 0 && errno == EAGAIN)
                return;     // more to come
            break;          // the end (or an error)
        }
        notifier->setEnabled(false);
        ::close(int(fd));
        done(QString::fromUtf8(*buffer), keep);
        notifier->deleteLater();
    });
}

void Clipboard::received(const QString &text, bool keep)
{
    if (text.isEmpty()) {
        forget();
        return;
    }
    m_text = text;
    m_secret = !keep;
    if (m_secret)
        m_forget.start();
    else
        m_forget.stop();
    if (keep) {
        m_history.removeAll(text);
        m_history.prepend(text);
        while (m_history.size() > HistorySize)
            m_history.removeLast();
    }
    emit changed();
}

void Clipboard::setText(const QString &text)
{
    if (!m_device || text.isEmpty())
        return;
    QHash<QString, QByteArray> data;
    for (const QString &t : TextTypes)
        data.insert(t, text.toUtf8());
    ++m_generation;
    own(data);
    m_text = text;
    m_secret = false;
    m_forget.stop();
    m_history.removeAll(text);
    m_history.prepend(text);
    emit changed();
}

void Clipboard::clearHistory()
{
    m_history.clear();
    if (!m_text.isEmpty())
        m_history << m_text;
    emit changed();
}
