// ZeroTier's switch (ADR 0054): on and off through the root helper
// /usr/lib/mobarchy/zerotier (sudo, no PIN: sudoers.d/zz-mobarchy-zerotier). Not there at all
// where ZeroTier isn't installed.
#pragma once

#include <QObject>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

class ZeroTier : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool available READ available NOTIFY changed)    // installed on this phone
    Q_PROPERTY(bool on READ on NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    // its first network, as "name · address" (what there is of it), while on
    Q_PROPERTY(QString network READ network NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    // follow it while shown
    Q_PROPERTY(bool watching READ watching WRITE setWatching NOTIFY watchingChanged)

public:
    explicit ZeroTier(QObject *parent = nullptr);

    bool available() const { return m_available; }
    bool on() const { return m_on; }
    bool busy() const { return m_busy; }
    QString network() const { return m_network; }
    QString error() const { return m_error; }
    bool watching() const { return m_watch.isActive(); }
    void setWatching(bool on);

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void setOn(bool on);

signals:
    void changed();
    void watchingChanged();

private:
    void run(const QString &command);

    bool m_helper = false, m_available = false, m_on = false, m_busy = false;
    QString m_network, m_error;
    QTimer m_watch;
};
