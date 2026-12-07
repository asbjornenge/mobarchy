// One MPRIS player with playlists (org.mpris.MediaPlayer2.Playlists), by its bus name: a
// radio's channels (os/radio, ADR 0059). The board's radio card shows what is on, play and
// pause, and the playlists to switch between. The player may not be running: it is started
// by D-Bus when asked for (a channel tapped, play), and `installed` says whether it can be.
#pragma once

#include <QDBusMessage>
#include <QObject>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class PlaylistPlayer : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    // e.g. "org.mpris.MediaPlayer2.mobarchy_radio"
    Q_PROPERTY(QString service READ service WRITE setService NOTIFY serviceChanged)
    Q_PROPERTY(bool installed READ installed NOTIFY changed)   // running, or D-Bus can start it
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(QString identity READ identity NOTIFY changed)
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(QString artist READ artist NOTIFY changed)
    Q_PROPERTY(bool playing READ playing NOTIFY changed)
    // [{id (its object path), name}], and the active one's id
    Q_PROPERTY(QVariantList playlists READ playlists NOTIFY changed)
    Q_PROPERTY(QString active READ active NOTIFY changed)

public:
    explicit PlaylistPlayer(QObject *parent = nullptr);

    QString service() const { return m_service; }
    void setService(const QString &service);
    bool installed() const { return m_installed || m_running; }
    bool running() const { return m_running; }
    QString identity() const { return m_identity; }
    QString title() const { return m_title; }
    QString artist() const { return m_artist; }
    bool playing() const { return m_playing; }
    QVariantList playlists() const { return m_playlists; }
    QString active() const { return m_active; }

    Q_INVOKABLE void playPause();
    Q_INVOKABLE void activate(const QString &id);

signals:
    void serviceChanged();
    void changed();

private slots:
    void ownerChanged(const QString &name, const QString &, const QString &newOwner);
    void propertiesChanged(const QString &iface, const QVariantMap &changed, const QStringList &);

private:
    void lookActivatable();
    void readAll();
    void readPlaylists();
    void call(const QString &iface, const QString &method, const QVariantList &args = {});
    void takeMetadata(const QVariantMap &metadata);
    void takeActive(const QVariant &active);

    QString m_service;
    bool m_installed = false, m_running = false, m_playing = false;
    QString m_identity, m_title, m_artist, m_active;
    QVariantList m_playlists;
};
