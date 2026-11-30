// Haptic feedback, through the kernel's force-feedback interface (the first input device
// that can play effects): a click when a button acts, and a lighter tick when a gesture
// takes hold (the app switcher), and a long buzz for an alarm. Each the device's own
// waveform if device.toml names one ([haptics] click_, tick_, buzz_bank and _index: a custom
// effect's data), else a plain buzz (the tick shorter and weaker).
#pragma once

#include <QObject>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

class Haptics : public QObject
{
    Q_OBJECT
    QML_ELEMENT

public:
    explicit Haptics(QObject *parent = nullptr);
    ~Haptics() override;

    Q_INVOKABLE void click();
    Q_INVOKABLE void tick();
    // A long vibration (0.8 s), for an alarm ringing
    Q_INVOKABLE void buzz();
    // Whatever plays, stopped (a ringing that ends)
    Q_INVOKABLE void stop();

private:
    bool open();
    void play(int effect, int ms);
    void write(int effect, int value);

    int m_fd = -1;
    int m_click = -1;
    int m_tick = -1;
    int m_buzz = -1;
    bool m_tried = false;
    // Each effect stopped by us once its length has passed, not only by the driver: comet's
    // (cs40l26) lost the end of a long one when a call was answered, and it went on for good
    // (2026-11-28).
    QTimer m_stop;
    int m_playing = -1;
};
