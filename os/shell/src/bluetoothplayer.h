// The player that Bluetooth devices (a car, a headset) see and control: the one in charge
// (MediaPlayers), registered with BlueZ as one player that is always there, whichever app
// plays (org.bluez.Media1, RegisterPlayer). BlueZ calls it and tells the device what it has.
// Play while something plays pauses: a car that does not follow the player's state sends
// Play for both, as headsets' buttons do (HardwareKeys).
#pragma once

#include <QObject>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include "bluetooth.h"
#include "mediaplayers.h"

class BluetoothPlayer : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(Bluetooth *bluetooth MEMBER m_bluetooth WRITE setBluetooth NOTIFY set REQUIRED)
    Q_PROPERTY(MediaPlayers *media MEMBER m_media WRITE setMedia NOTIFY set REQUIRED)

public:
    explicit BluetoothPlayer(QObject *parent = nullptr);

    void setBluetooth(Bluetooth *bluetooth);
    void setMedia(MediaPlayers *media);
    MediaPlayers *media() const { return m_media; }

signals:
    void set();

private:
    void follow();
    void update();
    QVariantMap properties() const;

    Bluetooth *m_bluetooth = nullptr;
    MediaPlayers *m_media = nullptr;
    QString m_adapter;   // where it is registered
    QVariantMap m_told;  // what BlueZ knows
};
