// The clipboard, for the keyboard's paste button and its history (ADR 0016), over
// wlr-data-control: the shell sees every copy in the session and can set the clipboard
// itself. One instance, the shell's own (`keeper`), keeps what is copied: it takes every
// copy over from the app it was made in (all its types, a picture too), and is who hands it
// to the app pasting. Left with the app, a copy was gone when that app was closed, and not
// to be had while it was frozen out of sight (ADR 0051): a paste in the next app got nothing. The history is kept in memory only: copies are often passwords and
// codes. Copies a password manager marks as secret (1Password, KeePassXC) are not kept, not
// shown (the paste button says it is a secret, not what), and let go of after a minute; a
// clipboard emptied (a password manager does) empties the button too.
#pragma once

#include "qwayland-wlr-data-control-unstable-v1.h"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSocketNotifier>
#include <QStringList>
#include <QTimer>
#include <QtQml/qqmlregistration.h>
#include <QtWaylandClient/QWaylandClientExtension>

#include <functional>

class DataControlManager : public QWaylandClientExtensionTemplate<DataControlManager>,
                           public QtWayland::zwlr_data_control_manager_v1
{
    Q_OBJECT
public:
    DataControlManager() : QWaylandClientExtensionTemplate<DataControlManager>(2) {}
    void bind() { initialize(); }
};

class ClipboardOffer : public QtWayland::zwlr_data_control_offer_v1
{
public:
    explicit ClipboardOffer(struct ::zwlr_data_control_offer_v1 *object)
        : QtWayland::zwlr_data_control_offer_v1(object) {}
    ~ClipboardOffer() override { destroy(); }
    QStringList mimeTypes;

protected:
    void zwlr_data_control_offer_v1_offer(const QString &mime) override { mimeTypes << mime; }
};

class Clipboard;

class ClipboardDevice : public QtWayland::zwlr_data_control_device_v1
{
public:
    ClipboardDevice(struct ::zwlr_data_control_device_v1 *object, Clipboard *clipboard)
        : QtWayland::zwlr_data_control_device_v1(object), m_clipboard(clipboard) {}
    ~ClipboardDevice() override;

protected:
    void zwlr_data_control_device_v1_data_offer(struct ::zwlr_data_control_offer_v1 *id) override;
    void zwlr_data_control_device_v1_selection(struct ::zwlr_data_control_offer_v1 *id) override;
    void zwlr_data_control_device_v1_primary_selection(struct ::zwlr_data_control_offer_v1 *id) override;
    void zwlr_data_control_device_v1_finished() override;

private:
    Clipboard *m_clipboard;
    QHash<struct ::zwlr_data_control_offer_v1 *, ClipboardOffer *> m_offers;
};

class ClipboardSource : public QtWayland::zwlr_data_control_source_v1
{
public:
    ClipboardSource(struct ::zwlr_data_control_source_v1 *object, const QHash<QString, QByteArray> &data)
        : QtWayland::zwlr_data_control_source_v1(object), m_data(data) {}
    ~ClipboardSource() override { destroy(); }
    bool cancelled = false;

protected:
    void zwlr_data_control_source_v1_send(const QString &mime, int32_t fd) override;
    void zwlr_data_control_source_v1_cancelled() override { cancelled = true; }

private:
    QHash<QString, QByteArray> m_data;      // what each type offered is
};

class Clipboard : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    // What is on the clipboard now ("" if no text).
    Q_PROPERTY(QString text READ text NOTIFY changed)
    // ... marked secret by a password manager: not to be shown
    Q_PROPERTY(bool secret READ secret NOTIFY changed)
    // Earlier copies, newest first (text includes the current one).
    Q_PROPERTY(QStringList history READ history NOTIFY changed)
    Q_PROPERTY(bool supported READ supported NOTIFY supportedChanged)
    // The text selected (marked) in an app right now: the primary selection.
    Q_PROPERTY(QString selected READ selected NOTIFY selectedChanged)
    // The one instance that keeps what is copied (the shell's own).
    Q_PROPERTY(bool keeper MEMBER m_keeper)

public:
    explicit Clipboard(QObject *parent = nullptr);
    ~Clipboard() override;

    QString text() const { return m_text; }
    bool secret() const { return m_secret; }
    QString selected() const { return m_selected; }
    // Copy what is selected to the clipboard.
    Q_INVOKABLE void copySelection() { setText(m_selected); }
    QStringList history() const { return m_history; }
    bool supported() const { return m_device != nullptr; }

    // Put text on the clipboard (e.g. an earlier copy, to paste it in an app).
    Q_INVOKABLE void setText(const QString &text);
    Q_INVOKABLE void clearHistory();

    static constexpr int HistorySize = 20;
    static constexpr int MaxBytes = 1 << 20;
    static constexpr int SecretSeconds = 60;
    // What is taken over of one copy: no more than this much, in no more types, and what
    // its app hasn't handed over in this long is left out.
    static constexpr int KeepBytes = 32 << 20;
    static constexpr int KeepTypes = 32;
    static constexpr int KeepWaitMs = 3000;

signals:
    void changed();
    void supportedChanged();
    void selectedChanged();

private:
    friend class ClipboardDevice;
    void setup();
    void onSelection(ClipboardOffer *offer);
    void onPrimarySelection(ClipboardOffer *offer);
    // Read an offer's text, then call done(text, keep) (keep: not marked secret).
    void read(ClipboardOffer *offer, QPointer<QSocketNotifier> &reading,
              std::function<void(const QString &, bool)> done);
    void received(const QString &text, bool keep);
    // Take a copy over from its app: read every type, then offer them as the shell's.
    void takeOver(ClipboardOffer *offer);
    void own(const QHash<QString, QByteArray> &data);
    bool m_keeper = false;
    bool m_selectionSeen = false;   // the clipboard has said what it holds, after a start
    int m_generation = 0;       // of the selection: a take-over still reading an older one stops

    DataControlManager *m_manager;
    ClipboardDevice *m_device = nullptr;
    ClipboardSource *m_source = nullptr;
    QPointer<QSocketNotifier> m_reading, m_readingPrimary;
    QString m_text;
    bool m_secret = false;
    QTimer m_forget;            // a secret let go of
    void forget();
    QString m_selected;
    bool m_primarySeen = false;
    QStringList m_history;
};
