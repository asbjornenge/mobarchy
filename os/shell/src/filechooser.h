// Choosing files, for every app (ADR 0057): the desktop portal's file chooser
// (org.freedesktop.impl.portal.FileChooser) is the shell's. An app asks the portal for a
// file to open or a place to save; xdg-desktop-portal asks its backend, which is this
// (mobarchy.portal), and the owner chooses in the shell's sheet (FilePicker.qml): from the
// pictures as the Photos app has them, or from the folders. One request at a time; one that
// comes while another is up waits its turn.
#pragma once

#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QList>
#include <QObject>
#include <QStringList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class FileChooser : public QObject, protected QDBusContext
{
    Q_OBJECT
    QML_ELEMENT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.FileChooser")
    // A request is waiting for the owner.
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(bool multiple READ multiple NOTIFY changed)
    Q_PROPERTY(bool directory READ directory NOTIFY changed)    // a folder is asked for
    Q_PROPERTY(bool saving READ saving NOTIFY changed)          // a place to save
    // (saving) the names to save under: one, or (SaveFiles) several into one folder
    Q_PROPERTY(QStringList names READ names NOTIFY changed)
    // Only pictures (and videos) are asked for: the sheet opens on them.
    Q_PROPERTY(bool pictures READ pictures NOTIFY changed)
    // File name patterns asked for ("*.pdf"); empty for any.
    Q_PROPERTY(QStringList patterns READ patterns NOTIFY changed)
    // Where the app would start (a folder's path), if it said.
    Q_PROPERTY(QString folder READ folder NOTIFY changed)

public:
    explicit FileChooser(QObject *parent = nullptr);

    bool active() const { return !m_queue.isEmpty(); }
    QString title() const { return current().title; }
    bool multiple() const { return current().multiple; }
    bool directory() const { return current().directory; }
    bool saving() const { return current().saving; }
    QStringList names() const { return current().names; }
    bool pictures() const { return current().pictures; }
    QStringList patterns() const { return current().patterns; }
    QString folder() const { return current().folder; }

    // The owner's answer: the files (or the folder) chosen; saving, the folder to save in
    // and the name (one file).
    Q_INVOKABLE void choose(const QStringList &paths);
    Q_INVOKABLE void saveIn(const QString &folder, const QString &name = QString());
    Q_INVOKABLE void cancel();

public slots:
    // (each answers (u response, a{sv} results) when the owner has chosen: 0 with "uris",
    // 1 cancelled, 2 ended otherwise)
    Q_SCRIPTABLE void OpenFile(const QDBusObjectPath &handle, const QString &appId, const QString &parentWindow,
                               const QString &title, const QVariantMap &options, const QDBusMessage &message);
    Q_SCRIPTABLE void SaveFile(const QDBusObjectPath &handle, const QString &appId, const QString &parentWindow,
                               const QString &title, const QVariantMap &options, const QDBusMessage &message);
    Q_SCRIPTABLE void SaveFiles(const QDBusObjectPath &handle, const QString &appId, const QString &parentWindow,
                                const QString &title, const QVariantMap &options, const QDBusMessage &message);
    // (the request's own object: the app gave up)
    void closeRequest(const QString &handle);

signals:
    void changed();

private:
    struct Request {
        QDBusMessage message;
        QString handle;
        QString title;
        bool multiple = false, directory = false, saving = false, pictures = false;
        QStringList names, patterns;
        QString folder;
    };
    const Request &current() const;
    void ask(Request request, const QDBusObjectPath &handle, const QVariantMap &options);
    void answer(uint response, const QStringList &paths);

    QList<Request> m_queue;
    Request m_none;
};
