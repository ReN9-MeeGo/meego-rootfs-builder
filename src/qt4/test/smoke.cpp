#include <QtCore>
#include <QtDBus>
#include <cstdio>
class Q : public QObject { Q_OBJECT
public slots: void tick() { std::printf("event loop: timer fired\n"); qApp->quit(); } };
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    std::printf("qVersion=%s sizeof(qreal)=%d\n", qVersion(), (int)sizeof(qreal));
    QAtomicInt a(1); a.ref(); a.fetchAndAddOrdered(5);
    std::printf("atomic=%d testAndSet=%d\n", int(a), a.testAndSetOrdered(7, 9) ? 1 : 0);
    std::printf("regexp=%s\n", qPrintable(QString("MeeGo 1.2 Harmattan").section(QRegExp("\\s+"), 1, 1)));
    std::printf("dispatcher=%s\n", QAbstractEventDispatcher::instance()->metaObject()->className());
    QDBusMessage m = QDBusMessage::createMethodCall("org.x", "/", "org.x", "y");
    std::printf("dbus msg ok=%d\n", m.type() == QDBusMessage::MethodCallMessage);
    for (int i = 1; i < argc; ++i) {
        QPluginLoader pl(argv[i]);
        bool ok = pl.load();
        std::printf("plugin %s load=%d %s\n", qPrintable(QFileInfo(argv[i]).fileName()), ok, qPrintable(pl.errorString()));
    }
    Q q; QTimer::singleShot(10, &q, SLOT(tick()));
    return app.exec();
}
#include "smoke.moc"
