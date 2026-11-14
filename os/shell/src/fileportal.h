// One of the shell's apps asks for files (Messages: pictures to send): asked of the desktop
// portal, so it is the phone's own chooser that comes up (ADR 0057: the pictures or the
// folders, several at once). One request at a time. (The browser has the same, for a page's
// uploads: os/browser/src/fileportal.*; the two are separate programs.)
#pragma once

#include <QDBusObjectPath>
#include <QObject>
#include <QStringList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class FilePortal : public QObject
{
    Q_OBJECT
    QML_ELEMENT

public:
    explicit FilePortal(QObject *parent = nullptr);
    // Ask. accepted: what the page takes, as it says it ("image/*", "application/pdf",
    // ".pdf"); empty for anything. False if the portal can't be asked.
    Q_INVOKABLE bool open(const QString &title, bool multiple, bool directory, const QStringList &accepted);

signals:
    void chosen(const QStringList &paths);
    void cancelled();

private slots:
    void onResponse(uint response, const QVariantMap &results);

private:
    QString m_request;      // the request's object path, while one is out
    int m_serial = 0;
};
