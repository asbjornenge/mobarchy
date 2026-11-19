// Apps out of sight are frozen (ADR 0051): the kernel's cgroup freezer on each app's own
// unit (app-*.scope in app.slice, ADR 0027), so an app nobody looks at uses no CPU, as on
// other phones. Thawed the moment one of its windows is shown again.
//
// Not frozen: an app with a window in view, one that plays or records sound, and the ones
// the owner keeps running (their notifications come only while they run):
// ~/.config/mobarchy/keep-running and /usr/share/mobarchy/keep-running, an app id (or a part
// of one) a line.
#pragma once

#include "hyprland.h"

#include <QHash>
#include <QObject>
#include <QProcess>
#include <QSet>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

class AppFreezer : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool enabled MEMBER m_enabled NOTIFY settingsChanged)
    // the screen is on: off, no app is in view
    Q_PROPERTY(bool screenOn MEMBER m_screenOn NOTIFY settingsChanged)
    // how long out of sight before it is frozen (s)
    Q_PROPERTY(int grace MEMBER m_grace NOTIFY settingsChanged)
    // how many are frozen now
    Q_PROPERTY(int frozen READ frozen NOTIFY frozenChanged)

public:
    explicit AppFreezer(QObject *parent = nullptr);
    ~AppFreezer() override;

    int frozen() const { return int(m_frozen.size()); }
    Q_INVOKABLE void thawAll();
    // An app is about to be started or handed something (a second start hands its arguments
    // to the first, which must be awake to take them): thaw the units of that app.
    static void thawFor(const QString &appId);
    // Before a program is started: the frozen apps that run that same program are thawed.
    // Many programs are one process for all their windows and apps (Chromium: every web app
    // of a profile), and a second start only hands its errand to the first: frozen, the
    // first does not answer, and the second waits (Chromium: 20 s) and then kills it.
    static void thawProgram(const QString &program);

signals:
    void settingsChanged();
    void frozenChanged();

private:
    void look();                     // ask who plays sound, then decide()
    void decide(const QSet<int> &soundPids);
    bool kept(const QString &unit, const QStringList &classes) const;
    static QString unitOf(int pid);  // the app unit's cgroup directory, or empty
    static bool setFrozen(const QString &dir, bool frozen);

    Hyprland m_hyprland;
    QTimer m_soon;                   // events come in bursts
    QTimer m_tick;                   // the grace running out, sound stopping
    QProcess m_pactl;
    bool m_enabled = true;
    bool m_screenOn = true;
    int m_grace = 10;
    // until when nothing is frozen: the screens just changed
    qint64 m_awakeUntil = 0;
    QStringList m_keep;
    QHash<QString, qint64> m_unseenSince;   // unit -> when it went out of sight (ms)
    QSet<QString> m_frozen;
    static AppFreezer *s_instance;
};
