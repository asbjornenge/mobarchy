// mobarchy-zerotier: ZeroTier on and off, when it is needed (ADR 0054). An app from the
// store: not part of what a phone comes with.
#include <QGuiApplication>
#include <QQmlApplicationEngine>

int main(int argc, char *argv[])
{
    QGuiApplication::setDesktopFileName(QStringLiteral("org.mobarchy.ZeroTier"));
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("mobarchy-zerotier"));

    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("Mobarchy.ZeroTier", "Main");
    return app.exec();
}
